// CatFace - Orbit's screen becomes a cat's face that reacts to you.
//   - Eyes follow gravity: tilt Orbit and the cat looks "down".
//   - Moods: blinks; slow, sleepy blinks when left alone; dizzy spiral eyes
//     when shaken; annoyed when held upside down; happy when picked up again.
//   - Pet it: stroke the screen -> eyes close, hearts float up (and it purrs if a
//     speaker is fitted, see HAS_SPEAKER in audio.h).
//   - Falls asleep: zzz and dimmed screen, later the screen switches off.
//     To wake it, touch the screen, or pick it up and hold it upright for a
//     moment. Jiggling in a bag or loud sounds don't wake it or keep it awake.
//   - Hears you: a clap or loud sound -> wide eyes, ears twitch.
//   - Low battery: tired eyes and a pulsing battery on the forehead.
//
// Swipes (from the cat):
//   down  -> battery and settings on one page (swipe up to come back)
//   left  -> watch (swipe right to come back)
//   right -> music, while the phone plays something (swipe left to come back)
//   up    -> photo, once the app sent one (swipe down to come back)
// Each swipe slides the new page in from the side the finger moves away from.
// The photo stays: once it is on screen, Orbit comes back to it after the screen
// went dark, after a song showed over it, and after the status page.
// Music: when the phone starts a new song (YouTube Music or any player), Orbit
// shows its cover and name with back / play-pause / skip buttons for about a
// minute, then the screen goes dark. Touch or pick Orbit up to see it again.
// Photo: pick a picture in the app, choose the round part to show, and Orbit
// shows it turning slowly like a record (or staying upright, or still). A new
// photo comes up by itself; the screen still goes dark at the usual time.
// Phone app: connects over Bluetooth; Orbit shows the PIN on its screen the first
// time. The app changes the settings, sets the clock and sends photos and music.
//
// Board: Waveshare ESP32-S3-Touch-AMOLED-1.75. Same Arduino setup as WaterPuck
// (esp32 core 3.3.13, "GFX Library for Arduino" 1.6.x), plus the library
// "SensorLib" by Lewis He (0.3.x) for the touch chip.
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include "TouchDrvCSTXXX.hpp"
#include "qmi8658.h"
#include <Preferences.h>
#include "face.h"
#include "ui.h"
#include "audio.h"
#include "board.h"
#include "version.h"  // firmware version (raise ORBIT_FW_BUILD for each new release)
#include "ota.h"      // wireless updates from the phone app
#include "ble.h"      // Bluetooth link to the phone app (protocol/BLE.md), music.h, ams.h
#include "slide.h"    // pages slide in when you swipe
#include "driver/gpio.h"
#include "panel_send.h"   // whole frames to the panel with DMA

// ---- Board pins (Waveshare 1.75 pin_config.h)
constexpr int PIN_QSPI_CS = 12, PIN_QSPI_CLK = 38;
constexpr int PIN_QSPI_D0 = 4, PIN_QSPI_D1 = 5, PIN_QSPI_D2 = 6, PIN_QSPI_D3 = 7;
constexpr int PIN_AMOLED_RST = 39;
constexpr int PIN_I2C_SDA = 15, PIN_I2C_SCL = 14;
constexpr int PIN_TP_INT = 11, PIN_TP_RST = 40;

// ---- Settings ---------------------------------------------------------------
// Turns the face in quarter turns (0..3, clockwise) so it sits upright under the
// case's ears. If the cat looks sideways or upside down, change this and re-upload.
constexpr int FACE_ROTATION = 0;

// Brightness, sleep timer and hearing are set on Orbit (Settings) or on the
// app, and saved; these are only the defaults. See cat::Settings in ui.h.
constexpr uint8_t ASLEEP_BRIGHTNESS = 45;
constexpr uint32_t HAPPY_AFTER_S = 45;   // picked up after being still this long -> happy
constexpr int LOW_BATTERY_PERCENT = 15;  // at or below this (and not plugged in): tired cat
constexpr uint32_t MENU_TIMEOUT_S = 30;  // menu pages go back to the cat after this
const char* APP_PIN = "1020";            // PIN the phone app asks for once
// Music screen: dark this long after the song started or the last touch there.
// Set in the app (musicshow, saved); see cat::MUSIC_SHOW_OPTIONS.
uint8_t musicShow = 1;   // 1 minute
uint32_t musicShowS() { return cat::MUSIC_SHOW_OPTIONS[musicShow]; }
// How the song cover moves (app: mspin=0..4, as the photo's cat::SPIN_*). The
// title and buttons stay put. Default still: turning needs PHOTO_CPU_MHZ.
uint8_t musicSpin = cat::SPIN_STILL;
float coverAngle = 0, coverDrawnAngle = 1e9f;
// After waking up, the music screen waits this long for the phone to come
// back; with no phone it goes back to the cat.
constexpr uint32_t MUSIC_WAIT_PHONE_MS = 12000;
// The music screen only changes when the song does: redraw it this often.
constexpr uint32_t MUSIC_FRAME_MS = 1000;
// Photo screen: frame time while it turns. 25 ms = at most 40 fps; Orbit draws
// as fast as it can below that. While a photo turns (and only then) the CPU
// runs at full speed, PHOTO_CPU_MHZ.
constexpr uint32_t PHOTO_FRAME_MS = 25;
constexpr uint32_t PHOTO_CPU_MHZ = 240;

// Touch: if swipes or taps come out mirrored, flip these.
constexpr bool TOUCH_MIRROR_X = false, TOUCH_MIRROR_Y = false;
constexpr float SWIPE_PX = 90;           // a swipe moves at least this far...
constexpr uint32_t SWIPE_MS = 600;       // ...within this time
constexpr float WAKE_G = 0.10f;          // how much tilt counts as "moved"
constexpr float SHAKE_G = 0.45f;         // average jolt that makes it dizzy
// "Picked up": it moved, then was held calm and upright (cat's chin down) this long.
// Only this or a touch wakes Orbit or keeps it awake.
constexpr uint32_t LIFT_HOLD_MS = 600;
constexpr float LIFT_UPRIGHT = 0.35f;    // in-plane gravity towards the chin, in g
constexpr float CALM_G = 0.08f;          // jolts below this count as "held still"

// Power: CPU clock, frame time while awake / while the cat sleeps.
constexpr uint32_t CPU_MHZ = 160;
constexpr uint32_t FRAME_MS = 33, ASLEEP_FRAME_MS = 250;   // the sleeping cat only needs ~4 fps
// Screen off: the chip sleeps and checks for a pick-up this often; a touch wakes
// it at once through the touch chip's interrupt pin. Lower clock while off.
constexpr uint32_t OFF_CHECK_MS = 200;
constexpr uint32_t OFF_CPU_MHZ = 80;

// Motion sensor axes relative to the screen (copied from WaterPuck, already
// checked on this board).
constexpr int SCREEN_X_AXIS = 1, SCREEN_X_SIGN = +1;
constexpr int SCREEN_Y_AXIS = 0, SCREEN_Y_SIGN = -1;

// ---- Hardware ---------------------------------------------------------------
// Shared interface: the GFX library takes the QSPI bus only while it sends,
// so panel_send.h can stream frames over the same bus with DMA.
Arduino_DataBus* bus = new Arduino_ESP32QSPI(PIN_QSPI_CS, PIN_QSPI_CLK,
    PIN_QSPI_D0, PIN_QSPI_D1, PIN_QSPI_D2, PIN_QSPI_D3, true);
Arduino_CO5300* gfx = new Arduino_CO5300(bus, PIN_AMOLED_RST, 0, cat::N, cat::N, 6, 0, 0, 0);

// The frame is drawn in horizontal strips by two render tasks, one on each
// core, taking turns strip by strip; meanwhile each finished strip streams to
// the panel with DMA (panel_send.h). Four strip buffers: two per render task.
// 16 rows x 466 x 2 bytes = 14.9 KB, one DMA transfer per strip.
constexpr int STRIP = 16;                // rows per strip; must be even for this panel
constexpr int NSTRIPBUF = 4;
alignas(16) static uint16_t stripBufs[NSTRIPBUF][cat::N * STRIP];   // 4 x ~15 KB in fast internal RAM
// Send frames with DMA (panel_send.h). false = through the GFX library, as in 1.5.
constexpr bool DMA_SEND = true;

Qmi8658 imu;
TouchDrvCST92xx touch;
bool touchOk = false;
bool displayOk = false;
constexpr int OTA_MIN_BATTERY = 30;     // % needed for a wireless update (unless plugged in)
cat::Colors colors;
Preferences prefs;
cat::Settings settings;
cat::BatteryInfo battery;
uint32_t batteryReadMs = 0;

enum class Screen { Face, Watch, Status, PhoneCode, Updating, Music, Photo };
Screen screen = Screen::Face;
uint32_t screenSinceMs = 0, lastTouchUiMs = 0;
uint32_t musicShownMs = 0;           // music screen: when it last came up or was touched
// The back/play/skip buttons fade out 5 s after the page came up or the last tap;
// the title stays. A tap brings them back (without pressing one).
constexpr uint32_t MUSIC_BTN_SHOW_MS = 5000, MUSIC_BTN_FADE_MS = 400;
uint32_t musicBtnMs = 0;
float musicButtons(uint32_t now) {
  const uint32_t t = now - musicBtnMs;
  if (t <= MUSIC_BTN_SHOW_MS) return 1.f;
  if (t >= MUSIC_BTN_SHOW_MS + MUSIC_BTN_FADE_MS) return 0.f;
  return 1.f - (float)(t - MUSIC_BTN_SHOW_MS) / MUSIC_BTN_FADE_MS;
}
bool musicWhenDark = false;          // a song was playing when the screen went dark
bool photoPinned = false;            // the photo is "home": Orbit comes back to it
char slideDir = 0;                   // a swipe page change waiting to slide in ('L' 'R' 'U' 'D')
Screen slideFrom = Screen::Face;     // the page it slides away from
bool musicDirty = true;              // the music screen needs drawing
int pressed = -1;                    // highlighted button while a finger is on it
uint32_t pressedUntil = 0;

// ---- State ------------------------------------------------------------------
float gx = 0, gy = 1, lastGx = 0, lastGy = 1;   // gravity on the screen, smoothed
float faceGx = 0, faceGy = 1;                   // the same, in face coordinates
float shake = 0;
float lookX = 0, lookY = 0, lookVX = 0, lookVY = 0;
uint32_t lastUs = 0, lastActiveMs = 0;
uint32_t dizzyUntil = 0, petUntil = 0, startleUntil = 0, annoyedUntil = 0, happyUntil = 0;
uint32_t upsideSinceMs = 0;
uint32_t movedAtMs = 0, calmSinceMs = 0;
uint32_t nextBlinkMs = 0, blinkStartMs = 0, startleStartMs = 0;
uint32_t slashStartMs = 0xFFFF0000;   // far in the past: no slash at boot
uint32_t lastHeartMs = 0;
bool touching = false;
uint32_t touchStartMs = 0, lastTouchMs = 0;
float touchX = 0, touchY = 0, strokeDist = 0, touchX0 = 0, touchY0 = 0;
cat::Heart hearts[cat::FaceState::MAX_HEARTS];
int nHearts = 0;

enum class Mood { Normal, Sleepy, Asleep, Happy, Annoyed, Startled, Pet, Dizzy, Tired };
Mood mood = Mood::Normal, lastMood = Mood::Normal;
enum { AWAKE, OFF } power = AWAKE;

static bool before(uint32_t now, uint32_t until) { return (int32_t)(until - now) > 0; }
// Seconds since the last touch, pick-up or setting change. lastActiveMs can be a few ms
// AFTER the loop's `now` (the app sets it with millis()), so never let the
// difference go negative: as unsigned it would read as ~50 days and switch the screen off.
static uint32_t idleS(uint32_t now) { return (int32_t)(now - lastActiveMs) > 0 ? (now - lastActiveMs) / 1000 : 0; }
static float frand(float a, float b) { return a + (b - a) * (esp_random() / 4294967295.0f); }

// Screen vector -> face vector (undo FACE_ROTATION).
static void screenToFace(float sx, float sy, float& fx, float& fy) {
  switch (FACE_ROTATION & 3) {
    case 0: fx = sx;  fy = sy;  break;
    case 1: fx = sy;  fy = -sx; break;
    case 2: fx = -sx; fy = -sy; break;
    default: fx = -sy; fy = sx; break;
  }
}
static void screenPointToFace(float px, float py, float& fx, float& fy) {
  float c = (cat::N - 1) / 2.0f, x, y;
  screenToFace(px - c, py - c, x, y);
  fx = x + c; fy = y + c;
}

// ---- Settings, saved in flash -------------------------------------------------
uint8_t brightness() { return cat::BRIGHTNESS_LEVELS[settings.brightness]; }
uint32_t offAfterS() { return cat::SLEEP_OPTIONS[settings.sleep]; }   // 0 = never
uint32_t asleepAfterS() { uint32_t o = offAfterS(); return o ? min<uint32_t>(90, o / 2) : 90; }
uint32_t sleepyAfterS() { return min<uint32_t>(20, asleepAfterS() / 2); }

void loadSettings() {
  prefs.begin("orbit", false);
  settings.brightness = constrain(prefs.getInt("bri", settings.brightness), 0, 4);
  settings.sleep = constrain(prefs.getInt("slp", settings.sleep), 0, 5);
  settings.hearing = prefs.getBool("hear", settings.hearing);
  // Settings version 2: the screen-off default went from 5 min to 2 min (battery).
  // An Orbit that still has the old default 5 min saved moves to 2 min once;
  // any other choice made in the menu or the app is kept.
  if (prefs.getInt("ver", 1) < 2) {
    if (settings.sleep == 2) { settings.sleep = 1; prefs.putInt("slp", 1); }
    prefs.putInt("ver", 2);
  }
  musicShow = (uint8_t)constrain(prefs.getInt("mshow", musicShow), 0, 3);
  musicSpin = (uint8_t)constrain(prefs.getInt("mspin", musicSpin), 0, 4);
  prefs.remove("wpass");   // old website's Wi-Fi password, no longer used
}
void saveSettings() {
  prefs.putInt("bri", settings.brightness);
  prefs.putInt("slp", settings.sleep);
  prefs.putBool("hear", settings.hearing);
}

// What one frame shows. Filled by drawFrame() on the main loop; the render
// task only reads it (and the globals below) while drawFrame() waits for it.
struct FrameJob {
  const cat::FaceState* s;
  const cat::WatchView* w;
  const cat::MusicView* m;
  const cat::PhotoView* ph;
  float slashT, t, appear;
  bool panelOrder;   // swap each strip into the panel's byte order (for DMA sending)
};

// Draws rows [y, y + rows) of the frame into buf.
void renderStrip(const FrameJob& j, uint16_t* buf, int y, int rows) {
  cat::Strip strip{buf};
  // Screens that paint every visible pixel themselves skip clearing the strip.
  const bool full = (screen == Screen::Photo && cat::photoFillsScreen(*j.ph)) ||
                    (screen == Screen::Music && j.m->art);   // a cover fills the screen too
  if (!full)
    for (int i = 0; i < cat::N * rows; i++) buf[i] = colors.bg;
  {
    const auto& s = *j.s;
    const auto& w = *j.w;
    const auto& m = *j.m;
    const auto& ph = *j.ph;
    const float t = j.t, appear = j.appear, slashT = j.slashT;
    cat::Pen<cat::Strip> pen{&strip, FACE_ROTATION, y, y + rows};
    switch (screen) {
      case Screen::Face:
        cat::drawFace(pen, s, colors);
        if (mood == Mood::Tired) cat::drawLowBatteryBadge(pen, colors, t);
        break;
      case Screen::Watch: cat::drawWatch(pen, colors, w); break;
      case Screen::Status: cat::drawStatus(pen, colors, settings, battery, t, pressed); break;
      case Screen::Music: cat::drawMusic(pen, colors, m); break;
      case Screen::Photo: cat::drawPhoto(pen, colors, ph); break;
      case Screen::Updating:
        cat::drawUpdating(pen, colors, ota::state == ota::DONE ? 100 : ota::percent(), ota::state, t);
        break;
      case Screen::PhoneCode: {
        const char* e = ble::codeError();
        cat::drawPhoneCode(pen, colors, APP_PIN, e && !strcmp(e, "pin"), e && !strcmp(e, "wait"));
        break;
      }
    }
    if (screen != Screen::Face) cat::slash(pen, slashT, colors);
  }
}

// ---- Render tasks (one per core) -------------------------------------------------
// Strip k lives in buffer k % NSTRIPBUF and is drawn by task k % 2, so each task
// has two buffers of its own. Per buffer: "free" (the task may draw into it) and
// "ready" (drawn, the main loop may send it).
constexpr int NRENDER = 2;
SemaphoreHandle_t bufFree[NSTRIPBUF], bufReady[NSTRIPBUF];
QueueHandle_t jobQ[NRENDER];
TaskHandle_t renderTask[NRENDER] = {};
volatile uint32_t renderBusyUs[NRENDER] = {};   // last frame: time each task spent drawing
bool rendering = false;                          // both tasks are up
bool dmaSend = false;                            // panel_send.h is up

void renderLoop(void* arg) {
  const int me = (int)(intptr_t)arg;
  for (;;) {
    FrameJob j;
    xQueueReceive(jobQ[me], &j, portMAX_DELAY);
    uint32_t busy = 0;
    for (int k = me, y = me * STRIP; y < cat::N; k += NRENDER, y += NRENDER * STRIP) {
      const int b = k % NSTRIPBUF;
      xSemaphoreTake(bufFree[b], portMAX_DELAY);
      const int rows = min(STRIP, cat::N - y);
      const uint32_t t0 = micros();
      renderStrip(j, stripBufs[b], y, rows);
      if (j.panelOrder) panel::toPanelOrder(stripBufs[b], cat::N * rows);
      busy += micros() - t0;
      xSemaphoreGive(bufReady[b]);
    }
    renderBusyUs[me] = busy;
  }
}

void renderBegin() {
  for (int b = 0; b < NSTRIPBUF; b++) {
    bufFree[b] = xSemaphoreCreateBinary();
    bufReady[b] = xSemaphoreCreateBinary();
    if (!bufFree[b] || !bufReady[b]) return;
    xSemaphoreGive(bufFree[b]);
  }
  for (int i = 0; i < NRENDER; i++) {
    jobQ[i] = xQueueCreate(1, sizeof(FrameJob));
    if (!jobQ[i]) return;
  }
  // Priority 1, like the main loop: on core 0 Bluetooth's tasks have higher
  // priority and always come first; on core 1 the task draws while the main
  // loop waits for strips. 8 KB stack: the drawing code keeps small buffers on it.
  for (int i = 0; i < NRENDER; i++)
    if (xTaskCreatePinnedToCore(renderLoop, i ? "render1" : "render0", 8192, (void*)(intptr_t)i, 1,
                                &renderTask[i], i) != pdPASS)
      return;
  rendering = true;
}

// Frame timing, printed with the frame rate every 5 s (see the end of loop()).
struct FrameStats { uint32_t frames = 0, frameUs = 0, sendUs = 0, drawUs = 0; } frameStats;

void drawFrame(const cat::FaceState& s, const cat::WatchView& w,
               const cat::MusicView& m, float slashT, const cat::PhotoView& ph = cat::PhotoView(),
               uint16_t* into = nullptr) {
  // into: a whole N x N frame (PSRAM) to draw into instead of the panel (page slides).
  const uint32_t t0 = micros();
  const bool dma = !into && dmaSend && rendering;
  FrameJob j{&s, &w, &m, &ph, slashT, millis() / 1000.0f,
             fminf(1.f, (millis() - screenSinceMs) / 260.0f), dma};
  uint32_t sendUs = 0;
  if (rendering) {
    for (int i = 0; i < NRENDER; i++) xQueueSend(jobQ[i], &j, portMAX_DELAY);
    if (dma) {   // one stream: window once, then every strip right after the last
      gfx->startWrite();
      gfx->writeAddrWindow(0, 0, cat::N, cat::N);
      gfx->endWrite();
      panel::frameStart();
    }
    int pending = -1;   // DMA: strip whose transfer may still run
    for (int k = 0, y = 0; y < cat::N; k++, y += STRIP) {
      const int b = k % NSTRIPBUF, rows = min(STRIP, cat::N - y);
      xSemaphoreTake(bufReady[b], portMAX_DELAY);
      const uint32_t s0 = micros();
      if (dma) {
        panel::queue(stripBufs[b], cat::N * rows * 2, k);
        // Keep one transfer queued behind the one on the wire; free the buffer
        // of the strip before as soon as it has gone out.
        if (pending >= 0) { panel::waitOne(); xSemaphoreGive(bufFree[pending % NSTRIPBUF]); }
        pending = k;
      } else {
        if (into) memcpy(into + y * cat::N, stripBufs[b], cat::N * rows * 2);
        else gfx->draw16bitRGBBitmap(0, y, stripBufs[b], cat::N, rows);
        xSemaphoreGive(bufFree[b]);
      }
      sendUs += micros() - s0;
    }
    if (dma) {
      const uint32_t s0 = micros();
      panel::frameEnd();
      if (pending >= 0) xSemaphoreGive(bufFree[pending % NSTRIPBUF]);
      sendUs += micros() - s0;
    }
    const uint32_t d0 = renderBusyUs[0], d1 = renderBusyUs[1];
    frameStats.drawUs += d0 > d1 ? d0 : d1;
  } else {   // no render tasks (out of memory): draw and send one after the other
    uint32_t drawUs = 0;
    for (int y = 0; y < cat::N; y += STRIP) {
      const int rows = min(STRIP, cat::N - y);
      const uint32_t d0 = micros();
      renderStrip(j, stripBufs[0], y, rows);
      const uint32_t s0 = micros();
      drawUs += s0 - d0;
      if (into) memcpy(into + y * cat::N, stripBufs[0], cat::N * rows * 2);
      else gfx->draw16bitRGBBitmap(0, y, stripBufs[0], cat::N, rows);
      sendUs += micros() - s0;
    }
    frameStats.drawUs += drawUs;
  }
  frameStats.frames++;
  frameStats.sendUs += sendUs;
  frameStats.frameUs += micros() - t0;
}

// CPU clock: CPU_MHZ normally, PHOTO_CPU_MHZ while a photo turns, OFF_CPU_MHZ
// with the screen off. Only changed between frames (never while core 0 draws).
uint32_t cpuMhz = 0;
void setCpu(uint32_t mhz) {
  if (mhz == cpuMhz) return;
  setCpuFrequencyMhz(mhz);
  cpuMhz = mhz;
}

// The page Orbit goes back to by itself: the photo while it is pinned, else the cat.
Screen home() { return photoPinned && photo::have ? Screen::Photo : Screen::Face; }

void wakeUp(uint32_t now) {
  if (power == OFF) {
    power = AWAKE;
    setCpu(CPU_MHZ);
    gfx->displayOn();          // out of the panel's sleep mode
    imu.lowPower(false);
    audio::wake();
    screen = home();
    // A song was on when it went dark: show it again (the phone sends news in a
    // moment). The pinned photo wins: it comes back as it was.
    if (!photoPinned && musicWhenDark && music::known()) { screen = Screen::Music; musicShownMs = musicBtnMs = now; musicDirty = true; }
    screenSinceMs = now;
    ble::start();
  }
  gfx->setBrightness(brightness());
}

// dir: the swipe that asked for it ('L' 'R' 'U' 'D'), so the page slides in;
// 0 = page changes by itself (red slash instead).
void goTo(Screen sc, uint32_t now, char dir = 0) {
  if (sc == screen) return;
  if (dir && slide::ready()) { slideDir = dir; slideFrom = screen; slashStartMs = now - 60000; }
  else { slideDir = 0; slashStartMs = now; }
  screen = sc;
  screenSinceMs = now;
  pressed = -1;
  if (sc == Screen::Photo) photoPinned = true;
  if (sc == Screen::Music) { musicShownMs = musicBtnMs = now; musicDirty = true; }
  Serial.printf("screen %d\n", (int)sc);
}

// ---- Phone app hooks (called from ble.h) -------------------------------------
void appStatusJson(String& out) {
  board::Time t = board::readTime();
  char tm[40] = "";
  if (t.valid) snprintf(tm, sizeof tm, "%02d:%02d, %d.%d.%d", t.hour, t.minute, t.day, t.month, t.year);
  char buf[256];
  snprintf(buf, sizeof buf,
           "{\"percent\":%d,\"charging\":%d,\"usb\":%d,\"mv\":%d,\"brightness\":%d,"
           "\"sleep\":%d,\"hearing\":%d,\"time\":\"%s\",\"mood\":%d,\"fullin\":%d,\"musicshow\":%d,\"mspin\":%d}",
           battery.percent, battery.charging, battery.usb, battery.millivolts, settings.brightness,
           settings.sleep, settings.hearing, tm, (int)mood, battery.fullInMin, musicShow, musicSpin);
  out = buf;
}
bool appSet(const String& key, int v) {
  if (key == "brightness") settings.brightness = constrain(v, 0, 4);
  else if (key == "sleep") settings.sleep = constrain(v, 0, 5);
  else if (key == "hearing") settings.hearing = v != 0;
  else if (key == "musicshow") {   // how long a song stays on screen
    musicShow = (uint8_t)constrain(v, 0, 3);
    prefs.putInt("mshow", musicShow);
    return true;
  }
  else if (key == "mspin") {   // how the song cover moves
    musicSpin = (uint8_t)constrain(v, 0, 4);
    prefs.putInt("mspin", musicSpin);
    if (musicSpin == cat::SPIN_STILL) coverAngle = 0;
    musicDirty = true;
    return true;
  }
  else if (key == "spin") {   // how the photo turns, see photo_ui.h
    photo::spin = (uint8_t)constrain(v, 0, 4);
    prefs.putInt("spin", photo::spin);
    lastActiveMs = millis();
    return true;
  }
  else if (key == "photo") {   // photo=0: remove the photo
    if (v == 0) { photo::clear(); prefs.putUInt("phok", 0); }
    return true;
  }
  else if (key == "wake") {   // the app's WAKE UP button: the cat wakes up happy
    lastActiveMs = millis();
    happyUntil = millis() + 2600;
    audio::chirp();
    return true;
  }
  else return false;
  saveSettings();
  if (power == AWAKE && mood != Mood::Asleep) gfx->setBrightness(brightness());
  lastActiveMs = millis();
  return true;
}
void appSetTime(int64_t unixSeconds, int offsetMinutes) { board::setTime(unixSeconds, offsetMinutes); }

// A wireless update needs enough battery to finish (writing flash ~1 min).
const char* otaBlocker() {
  if (!battery.usb && battery.percent >= 0 && battery.percent < OTA_MIN_BATTERY) return "battery";
  return nullptr;
}

void readMotion(uint32_t now, float dt) {
  float a[3];
  if (!imu.read(a[0], a[1], a[2])) return;
  float sx = -SCREEN_X_SIGN * a[SCREEN_X_AXIS];
  float sy = -SCREEN_Y_SIGN * a[SCREEN_Y_AXIS];
  gx += (sx - gx) * 0.35f;
  gy += (sy - gy) * 0.35f;
  screenToFace(gx, gy, faceGx, faceGy);

  // Shaking: average of how far the total pull is from a calm 1 g.
  float mag = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
  shake += (fabsf(mag - 1.f) - shake) * fminf(1.f, dt / 0.35f);
  if (shake > SHAKE_G) { dizzyUntil = now + 3500; shake = 0; }

  // Upside down: gravity pulls towards the cat's forehead.
  float inPlane = sqrtf(faceGx * faceGx + faceGy * faceGy);
  if (faceGy < -0.55f && inPlane > 0.6f) {
    if (!upsideSinceMs) upsideSinceMs = now;
    if (now - upsideSinceMs > 400) annoyedUntil = now + 900;
  } else {
    upsideSinceMs = 0;
  }

  // Attention = picked up: it moved, then was held calm and upright for a moment.
  // Jiggling in a bag keeps moving (never calm long enough) and doesn't count.
  bool moved = fabsf(gx - lastGx) + fabsf(gy - lastGy) > WAKE_G;
  if (moved) { lastGx = gx; lastGy = gy; movedAtMs = now; }
  if (moved || fabsf(mag - 1.f) > CALM_G) calmSinceMs = 0;
  else if (!calmSinceMs) calmSinceMs = now;
  if (movedAtMs && calmSinceMs && now - calmSinceMs >= LIFT_HOLD_MS && faceGy > LIFT_UPRIGHT) {
    movedAtMs = 0;
    if (idleS(now) >= HAPPY_AFTER_S) { happyUntil = now + 2600; audio::chirp(); }
    lastActiveMs = now;
    if (power == OFF) wakeUp(now);
  }
}

// ---- Touch: taps and swipes for the menus, slow strokes to pet the cat --------
void onSwipe(char dir, uint32_t now) {   // 'L' 'R' 'U' 'D' = direction the finger moved
  Serial.printf("swipe %c\n", dir);
  switch (screen) {
    case Screen::Face:
      if (dir == 'D') goTo(Screen::Status, now, dir);
      if (dir == 'L') goTo(Screen::Watch, now, dir);
      if (dir == 'R' && music::known()) goTo(Screen::Music, now, dir);
      if (dir == 'U' && photo::have) goTo(Screen::Photo, now, dir);
      break;
    case Screen::Photo:
      if (dir == 'D') { photoPinned = false; goTo(Screen::Face, now, dir); }
      break;
    case Screen::Music:
      if (dir == 'L' || dir == 'U') goTo(home(), now, dir);
      if (dir == 'D') goTo(Screen::Status, now, dir);
      break;
    case Screen::Watch:
      if (dir == 'R') goTo(Screen::Face, now, dir);
      if (dir == 'D') goTo(Screen::Status, now, dir);
      break;
    case Screen::Status:
      if (dir == 'U') goTo(home(), now, dir);
      break;
    default: break;   // phone code, update: stay until done
  }
}

void onTap(float x, float y, uint32_t now) {
  Serial.printf("tap %.0f %.0f\n", x, y);
  int hit = -1;
  switch (screen) {
    case Screen::Status:
      hit = cat::settingsHit(x, y);
      if (hit == 0) settings.brightness = max(0, settings.brightness - 1);
      if (hit == 1) settings.brightness = min(4, settings.brightness + 1);
      if (hit == 2) settings.sleep = max(0, settings.sleep - 1);
      if (hit == 3) settings.sleep = min(5, settings.sleep + 1);
      if (hit == 4) settings.hearing = !settings.hearing;
      if (hit >= 0) { saveSettings(); gfx->setBrightness(brightness()); }
      break;
    case Screen::Music:
      if (musicButtons(now) < 0.5f) {   // buttons hidden: this tap only brings them back
        musicBtnMs = now;
        musicShownMs = now;
        musicDirty = true;
        break;
      }
      musicBtnMs = now;
      hit = cat::musicHit(x, y);
      if (hit >= 0) {
        ble::musicButton((music::Button)hit);
        music::pressedLocally((music::Button)hit);
        musicDirty = true;
      }
      musicShownMs = now;
      break;
    default: break;
  }
  if (hit >= 0) { pressed = hit; pressedUntil = now + 160; }
}

void readTouch(uint32_t now) {
  if (!touchOk) return;
  int16_t tx[1], ty[1];
  if (touch.getPoint(tx, ty, 1) > 0) {
    float px = TOUCH_MIRROR_X ? cat::N - 1 - tx[0] : tx[0];
    float py = TOUCH_MIRROR_Y ? cat::N - 1 - ty[0] : ty[0];
    float fx, fy;
    screenPointToFace(px, py, fx, fy);
    if (!touching) {
      touching = true; touchStartMs = now; strokeDist = 0;
      touchX0 = fx; touchY0 = fy;
    } else {
      strokeDist += hypotf(fx - touchX, fy - touchY);
    }
    touchX = fx; touchY = fy;
    lastTouchMs = now;
    lastTouchUiMs = now;
    if (idleS(now) >= HAPPY_AFTER_S && screen == Screen::Face) audio::chirp();
    lastActiveMs = now;
    if (power == OFF) { wakeUp(now); touchStartMs = 0; }   // this touch only wakes it
  } else if (touching && now - lastTouchMs > 120) {
    touching = false;
    if (!touchStartMs) return;
    const float dx = touchX - touchX0, dy = touchY - touchY0;
    const uint32_t held = lastTouchMs - touchStartMs;
    if (held < SWIPE_MS && fmaxf(fabsf(dx), fabsf(dy)) > SWIPE_PX) {
      if (fabsf(dx) > fabsf(dy) * 1.4f) onSwipe(dx < 0 ? 'L' : 'R', now);
      else if (fabsf(dy) > fabsf(dx) * 1.4f) onSwipe(dy < 0 ? 'U' : 'D', now);
      petUntil = 0;   // a swipe is not petting
    } else if (held < 450 && strokeDist < 30) {
      onTap(touchX0, touchY0, now);
    }
  }
  // Petting: a slow stroke or a finger resting on the cat (fast swipes don't count).
  if (screen == Screen::Face && touching && touchStartMs) {
    uint32_t held = now - touchStartMs;
    if ((held > 350 && strokeDist > 60) || held > 800) petUntil = now + 1500;
  }
}

void updateHearts(uint32_t now, float dt, bool spawn) {
  if (spawn && now - lastHeartMs > 230 && nHearts < cat::FaceState::MAX_HEARTS) {
    lastHeartMs = now;
    float x = touching ? touchX + frand(-40, 40) : frand(130, 336);
    float y = touching ? fminf(touchY, 380.f) : frand(330, 390);
    hearts[nHearts++] = {x, y, frand(13, 22), frand(1.2f, 1.8f)};
  }
  for (int i = 0; i < nHearts;) {
    hearts[i].y -= 95 * dt;
    hearts[i].x += 18 * sinf(hearts[i].y * 0.05f) * dt;
    hearts[i].life -= dt;
    if (hearts[i].life <= 0 || hearts[i].y < -30) hearts[i] = hearts[--nHearts];
    else i++;
  }
}

void setup() {
  setCpu(CPU_MHZ);   // full speed (240) only adds heat; only while a photo turns
  Serial.begin(115200);
  ota::checkBoot();   // a just-installed version starts "on trial" (see ota.h)
  Serial.println(ORBIT_FW_MARKER);
  loadSettings();

  displayOk = gfx->begin(80000000);
  // The main loop gets priority 2, above the render task on its core, so it
  // queues each finished strip at once and the DMA stream never waits.
  vTaskPrioritySet(nullptr, 2);
  renderBegin();   // two render tasks, one per core (see drawFrame)
  if (displayOk && DMA_SEND) dmaSend = panel::begin(PIN_QSPI_CS, 80000000);
  Serial.printf("display: %s, %s\n", rendering ? "drawing on both cores" : "drawing on one core",
                dmaSend ? "DMA send" : "GFX send");
  if (!displayOk) Serial.println("Display did not start.");
  gfx->fillScreen(0x0000);
  gfx->setBrightness(brightness());

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  if (imu.begin()) Serial.printf("QMI8658 found at 0x%02X\n", imu.addr);
  else Serial.println("QMI8658 not found.");

  touch.setPins(PIN_TP_RST, PIN_TP_INT);
  touchOk = touch.begin(Wire, CST92XX_SLAVE_ADDRESS, PIN_I2C_SDA, PIN_I2C_SCL);
  if (touchOk) {
    touch.setMaxCoordinates(cat::N, cat::N);
    touch.setMirrorXY(true, true);
    pinMode(PIN_TP_INT, INPUT_PULLUP);   // read before light sleep (touch wakes the chip)
    Serial.println("Touch ok");
  } else {
    Serial.println("Touch chip not found (petting off).");
  }
  Wire.setClock(400000);

  board::batteryBegin();
  battery = board::readBattery();
  Serial.printf("battery: %d%%, %d mV, usb %d, charging %d\n", battery.percent,
                battery.millivolts, battery.usb, battery.charging);
  board::Time t = board::readTime();
  Serial.printf("clock: %s %02d:%02d\n", t.valid ? "set" : "not set", t.hour, t.minute);

  audio::begin();

  music::begin();
  photo::begin(prefs.getUInt("phok", 0), (uint8_t)prefs.getInt("spin", cat::SPIN_SLOW));
  ble::begin(APP_PIN);
  ble::start();

  lastUs = micros();
  lastActiveMs = millis();
  nextBlinkMs = millis() + 2000;
}

// Time to 100 %: how fast the % climbed over the last few points while charging.
// The first estimate shows after the % has gone up twice (a few minutes). The last
// ~15 % charge slower, so it adds a little for those.
void estimateFull(uint32_t now) {
  static uint32_t stepMs[6];
  static int stepPct[6], nSteps = 0, lastPct = -1;
  if (!battery.charging || battery.percent < 0) { nSteps = 0; lastPct = -1; battery.fullInMin = -1; return; }
  if (lastPct >= 0 && battery.percent > lastPct) {
    if (nSteps == 6) {
      for (int i = 0; i < 5; i++) { stepMs[i] = stepMs[i + 1]; stepPct[i] = stepPct[i + 1]; }
      nSteps = 5;
    }
    stepMs[nSteps] = now; stepPct[nSteps] = battery.percent; nSteps++;
  }
  if (lastPct < 0 || battery.percent > lastPct) lastPct = battery.percent;
  battery.fullInMin = -1;
  if (nSteps < 2) return;
  float msPerPct = (stepMs[nSteps - 1] - stepMs[0]) / (float)(stepPct[nSteps - 1] - stepPct[0]);
  int left = 100 - battery.percent;
  float slowPart = fminf(left, 15);   // above 85 %: about half the speed
  float ms = (left + slowPart) * msPerPct;
  battery.fullInMin = (int)(ms / 60000.f + 0.5f);
}

void loop() {
  uint32_t nowUs = micros();
  float dt = (nowUs - lastUs) * 1e-6f;
  if (dt > 0.1f) dt = 0.1f;
  lastUs = nowUs;
  uint32_t now = millis();

  ota::loop(displayOk && ble::server);   // write firmware bytes, confirm a new version
  ble::loop();

  // ---- Wireless update running: show progress, never sleep, skip the cat.
  // (Also covers a few seconds after a failed update, so you can read why.)
  static uint32_t otaScreenUntil = 0;
  if (ota::busy()) otaScreenUntil = now + 4000;
  if (ota::busy() || before(now, otaScreenUntil)) {
    lastActiveMs = now;
    if (power == OFF) wakeUp(now);
    if (screen != Screen::Updating) goTo(Screen::Updating, now);
    static uint32_t drawnAt = 0;
    if (now - drawnAt > 400) {   // a few frames a second is plenty; the rest goes to Bluetooth
      drawnAt = now;
      drawFrame(cat::FaceState(), cat::WatchView(), cat::MusicView(), -1);
    }
    delay(2);
    return;
  }
  if (screen == Screen::Updating) goTo(Screen::Face, now);
  if (ota::takeJustUpdated()) {   // first start of a new version went fine
    happyUntil = now + 2600;
    audio::chirp();
  }
  // ---- Music from the phone: a new song comes up on its own screen for a minute.
  {
    const uint8_t ev = music::loop();
    if (ev & music::CHANGED) musicDirty = true;
    if ((ev & music::NEW_SONG) && power == AWAKE &&
        (screen == Screen::Face || screen == Screen::Watch || screen == Screen::Music ||
         screen == Screen::Photo)) {   // over the photo too; it comes back afterwards
      goTo(Screen::Music, now);
      musicShownMs = musicBtnMs = now;   // a new song shows its buttons again
      lastActiveMs = now;   // wakes a sleepy cat, the screen stays on meanwhile
    }
    if ((ev & music::STOPPED) && screen == Screen::Music) goTo(home(), now);
  }
  // ---- A new photo from the app: show it (the screen-off timer starts over, as for a setting).
  if (photo::loop()) {
    prefs.putUInt("phok", photo::shownKey);
    if (power == AWAKE) {
      goTo(Screen::Photo, now);
      lastActiveMs = now;
    }
  }
  if (!photo::have) photoPinned = false;
  if (screen == Screen::Photo && !photo::have) goTo(Screen::Face, now);   // removed from the app
  if (photo::takeChanged()) ble::notifyAll();   // the app waits for "pho" (or "phoerr")
  readMotion(now, dt);
  readTouch(now);
  if (audio::takeLoud() && power == AWAKE && settings.hearing) {
    startleUntil = now + 1600; startleStartMs = now;   // startles, but doesn't keep it awake
  }
  if (now - batteryReadMs > 2000) {
    batteryReadMs = now;
    battery = board::readBattery();
    estimateFull(now);
  }

  // ---- Power: screen off after a long rest, check 10x a second for touch or a pick-up.
  // The music screen goes dark a minute after the song came up or the last touch.
  uint32_t still = idleS(now);
  if (screen == Screen::Music && touching) musicShownMs = now;
  const bool musicDone = screen == Screen::Music && now - musicShownMs >= musicShowS() * 1000;
  if (musicDone && !offAfterS()) goTo(home(), now);   // "never" sleep: back to the cat (or photo)
  if (power == AWAKE && offAfterS() && (still >= offAfterS() || musicDone) && !ota::busy()) {   // never during an update
    power = OFF;
    musicWhenDark = music::playing();
    if (musicDone) Serial.printf("music: screen dark after %u s on the song\n", (unsigned)((now - musicShownMs) / 1000));
    gfx->setBrightness(0);
    gfx->fillScreen(0x0000);
    gfx->displayOff();         // panel sleep mode: a black AMOLED still draws power, this doesn't
    imu.lowPower(true);
    audio::sleep();            // microphone (and speaker) chips off
    ble::stop();   // the app reconnects by itself when Orbit wakes up
    setCpu(OFF_CPU_MHZ);
  }
  if (power == OFF) {
    // On battery, sleep the chip between checks. On USB, stay awake so the USB
    // port (uploads, serial) keeps working.
    if (!battery.usb) {
      Serial.flush();
      esp_sleep_enable_timer_wakeup(OFF_CHECK_MS * 1000);
      // Touch wakes the chip right away (the touch chip pulls its INT pin low).
      // Only if the pin is high now; if it's stuck low we just use the timer.
      const gpio_num_t tpInt = (gpio_num_t)PIN_TP_INT;
      const bool touchWake = touchOk && digitalRead(PIN_TP_INT) == HIGH;
      if (touchWake) {
        gpio_wakeup_enable(tpInt, GPIO_INTR_LOW_LEVEL);
        esp_sleep_enable_gpio_wakeup();
      }
      esp_light_sleep_start();
      if (touchWake) {
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
        gpio_wakeup_disable(tpInt);
      }
    } else {
      delay(OFF_CHECK_MS);
    }
    return;
  }

  // The status page falls back to the cat (or the pinned photo) when nobody touches it.
  if (screen == Screen::Status && now - lastTouchUiMs > MENU_TIMEOUT_S * 1000 &&
      now - screenSinceMs > MENU_TIMEOUT_S * 1000)
    goTo(home(), now);
  if (pressed >= 0 && (int32_t)(now - pressedUntil) > 0 && !touching) { pressed = -1; musicDirty = true; }
  // Woken up on the music screen but no phone came back: back to the cat.
  if (screen == Screen::Music && !music::linked() && now - screenSinceMs > MUSIC_WAIT_PHONE_MS)
    goTo(home(), now);

  // ---- A phone wants to connect: show the code to type, then a happy cat.
  // A phone waiting for the code also keeps Orbit awake meanwhile.
  // Only for the Orbit app (not a paired phone on its own) and at most a minute
  // per connection (ble::CODE_MAX_MS), so it can never keep Orbit awake for long.
  if (ble::waitingForCode()) {
    lastActiveMs = now;
    if (screen != Screen::PhoneCode) { Serial.println("code screen: the app waits for the code"); goTo(Screen::PhoneCode, now); }
  } else if (screen == Screen::PhoneCode) {
    goTo(home(), now);
  }
  if (ble::takeUnlocked()) {
    happyUntil = now + 2600;
    audio::chirp();
    lastActiveMs = now;
  }

  // ---- Pick the mood (most important first)
  const bool lowBattery = battery.percent >= 0 && battery.percent <= LOW_BATTERY_PERCENT && !battery.usb;
  if (before(now, dizzyUntil)) mood = Mood::Dizzy;
  else if (before(now, petUntil)) mood = Mood::Pet;
  else if (before(now, startleUntil)) mood = Mood::Startled;
  else if (before(now, annoyedUntil)) mood = Mood::Annoyed;
  else if (before(now, happyUntil)) mood = Mood::Happy;
  else if (still >= asleepAfterS()) mood = Mood::Asleep;
  else if (lowBattery) mood = Mood::Tired;
  else if (still >= sleepyAfterS()) mood = Mood::Sleepy;
  else mood = Mood::Normal;

  if (mood != lastMood) {
    if (mood == Mood::Dizzy || mood == Mood::Annoyed || mood == Mood::Happy ||
        mood == Mood::Startled)
      slashStartMs = now;
    if (mood == Mood::Asleep) gfx->setBrightness(min(ASLEEP_BRIGHTNESS, brightness()));
    if (lastMood == Mood::Asleep) gfx->setBrightness(brightness());
    Serial.printf("mood %d\n", (int)mood);
    lastMood = mood;
  }
  audio::purr = mood == Mood::Pet && screen == Screen::Face;

  // ---- Pupils: springy chase of "down", so they lag and wobble a little.
  {
    float tx = faceGx, ty = faceGy, m = sqrtf(tx * tx + ty * ty);
    if (m > 1) { tx /= m; ty /= m; }
    const float w = 6.2831853f * 2.2f, damp = 0.35f;
    lookVX += (w * w * (tx - lookX) - 2 * damp * w * lookVX) * dt;
    lookVY += (w * w * (ty - lookY) - 2 * damp * w * lookVY) * dt;
    lookX += lookVX * dt; lookY += lookVY * dt;
  }

  // ---- Blinks: quick ones when awake, slow ones when sleepy or tired.
  float lid = 0;
  bool slow = mood == Mood::Sleepy || mood == Mood::Tired;
  uint32_t blinkLen = slow ? 1100 : 170;
  if (!blinkStartMs && now >= nextBlinkMs) blinkStartMs = now;
  if (blinkStartMs) {
    uint32_t t = now - blinkStartMs;
    if (t < blinkLen) {
      lid = sinf(3.14159f * t / blinkLen);
    } else {
      blinkStartMs = 0;
      nextBlinkMs = now + (uint32_t)(slow ? frand(3500, 6500) : frand(2200, 6000));
    }
  }
  if (mood == Mood::Sleepy) lid = 0.48f + 0.52f * lid;
  if (mood == Mood::Tired) lid = 0.62f + 0.38f * lid;

  // ---- Build the face
  cat::FaceState s;
  s.time = now / 1000.0f;
  s.lookX = lookX; s.lookY = lookY;
  s.lid = lid;
  switch (mood) {
    case Mood::Dizzy:
      s.eyes = cat::Eyes::Spiral; s.mouth = cat::Mouth::Wobbly; s.spin = s.time * 7;
      break;
    case Mood::Pet:
      s.eyes = cat::Eyes::ClosedHappy; s.blush = true;
      break;
    case Mood::Startled:
      s.eyes = cat::Eyes::Wide; s.mouth = cat::Mouth::SmallO;
      s.twitch = (now - startleStartMs) < 700 ? (now - startleStartMs) / 1000.0f : -1;
      break;
    case Mood::Annoyed:
      s.angry = true; s.mouth = cat::Mouth::Frown; s.lid = 0;
      break;
    case Mood::Happy:
      s.eyes = cat::Eyes::ClosedHappy; s.mouth = cat::Mouth::OpenSmile; s.blush = true;
      break;
    case Mood::Asleep:
      s.eyes = cat::Eyes::ClosedSleep; s.zzz = s.time;
      break;
    case Mood::Tired:
      s.mouth = cat::Mouth::Frown;
      break;
    default: break;
  }
  const float slashT = now - slashStartMs < 350 ? (now - slashStartMs) / 350.0f : -1;
  if (screen == Screen::Face) s.slash = slashT;

  updateHearts(now, dt, mood == Mood::Pet && screen == Screen::Face);
  for (int i = 0; i < nHearts; i++) s.hearts[i] = hearts[i];
  s.nHearts = nHearts;

  // Views are built for the page on screen, and during a slide also for the page
  // it slides away from.
  auto shows = [&](Screen x) { return screen == x || (slideDir && slideFrom == x); };

  // ---- Watch
  cat::WatchView w;
  if (shows(Screen::Watch)) {
    static board::Time t{};
    static uint32_t readAt = 0;
    if (now - readAt > 250) { readAt = now; t = board::readTime(); }
    w.valid = t.valid; w.hour = t.hour; w.minute = t.minute; w.second = t.second;
    w.weekday = t.weekday; w.day = t.day; w.month = t.month;
    w.lookX = lookX; w.lookY = lookY; w.lid = mood == Mood::Asleep ? 0.9f : lid * 0.8f;
  }

  // ---- Music screen
  cat::MusicView mv;
  bool draw = true;
  if (shows(Screen::Music)) {
    mv.title = music::now.title;
    mv.artist = music::now.artist;
    mv.playing = music::playing();
    mv.art = music::cover();
    mv.linked = music::linked();
    mv.pressed = pressed;
    mv.artKey = music::artKeyShown;
    mv.buttons = musicButtons(now);
    // The cover turns like the photo (setting mspin); still = the fast kept copy
    mv.turning = mv.art && musicSpin != cat::SPIN_STILL;
    if (mv.turning && power == AWAKE &&
        photo::turnAngle(musicSpin, coverAngle, coverDrawnAngle, dt, faceGx, faceGy))
      musicDirty = true;
    mv.angle = coverAngle;
    static float drawnButtons = 1.f;
    if (mv.buttons != drawnButtons) { drawnButtons = mv.buttons; musicDirty = true; }   // fading: every frame
    static uint32_t drawnMs = 0;
    static bool wasLinked = true;
    if (mv.linked != wasLinked) { wasLinked = mv.linked; musicDirty = true; }
    // Nothing moves here: draw only when something changed (saves battery).
    draw = musicDirty || now - slashStartMs < 450 || now - drawnMs > MUSIC_FRAME_MS;
    if (draw) { drawnMs = now; musicDirty = false; }
  }

  // ---- Photo screen: turning, upright or still. Draw only when it moved.
  cat::PhotoView pv;
  if (shows(Screen::Photo)) {
    pv.img = photo::img;
    const bool moved = photo::turn(dt, faceGx, faceGy);
    pv.angle = photo::angle;
    static uint32_t drawnMs = 0;
    draw = moved || now - slashStartMs < 450 || now - drawnMs > MUSIC_FRAME_MS;
    if (draw) drawnMs = now;
  }

  // Full speed only while a photo turns on a lit screen; everything else at CPU_MHZ.
  setCpu((screen == Screen::Photo && pv.img && photo::spin != cat::SPIN_STILL) || (screen == Screen::Music && mv.turning)
             ? PHOTO_CPU_MHZ : CPU_MHZ);
  if (slideDir) {
    // Swipe: draw the old and the new page into two full frames, then slide.
    const Screen to = screen;
    screen = slideFrom;
    drawFrame(s, w, mv, -1, pv, slide::from);
    screen = to;
    drawFrame(s, w, mv, -1, pv, slide::to);
    slide::run(slideDir, FACE_ROTATION, stripBufs[0], STRIP, colors.red,
               [](int y, uint16_t* buf, int rows) { gfx->draw16bitRGBBitmap(0, y, buf, cat::N, rows); });
    slideDir = 0;
    lastUs = micros();   // the slide's time doesn't count as one long frame
  } else if (draw) drawFrame(s, w, mv, slashT, pv);

  // Frame cap: about 30 fps awake, 10 fps while the cat sleeps. The rest of the
  // time the CPU idles instead of drawing frames nobody can tell apart.
  {
    uint32_t frameMs = (mood == Mood::Asleep && screen == Screen::Face) ? ASLEEP_FRAME_MS
                       : (screen == Screen::Music && !draw)               ? 100
                       : screen == Screen::Photo || (screen == Screen::Music && mv.turning) ? PHOTO_FRAME_MS
                                                                          : FRAME_MS;
    // Keep looking at the touch chip while waiting, so a quick tap isn't missed
    // between the sleeping cat's slow frames.
    while (millis() - now + 40 < frameMs && !touching) { delay(40); readTouch(millis()); }
    uint32_t spent = millis() - now;
    if (spent < frameMs) delay(frameMs - spent);
  }

  // Every 5 s: frames actually drawn per second, and where a frame's time went:
  // "send" = the main loop handing strips to the panel (with DMA mostly waiting
  // for the wire), "draw" = the busier of the two render tasks (at the same
  // time). A frame takes about max(send, draw) + a little. On the photo screen
  // the line also says how it moves.
  static uint32_t loops = 0, fpsT = 0;
  loops++;
  if (now - fpsT > 5000) {
    const float secs = (now - fpsT) / 1000.0f;
    const uint32_t f = frameStats.frames ? frameStats.frames : 1;
    static const char* SPIN_NAMES[] = {"still", "slow", "medium", "fast", "upright"};
    char photoInfo[48] = "";
    if (screen == Screen::Photo)
      snprintf(photoInfo, sizeof photoInfo, " | photo %s (spin=%d)",
               photo::spin <= 4 ? SPIN_NAMES[photo::spin] : "?", photo::spin);
    Serial.printf("screen %d: %.1f fps drawn (%.1f loops/s) | frame %.1f ms: send %.1f, draw %.1f (%s, %s)%s | "
                  "%u MHz | battery %d%%\n",
                  (int)screen, frameStats.frames / secs, loops / secs, frameStats.frameUs / 1000.0f / f,
                  frameStats.sendUs / 1000.0f / f, frameStats.drawUs / 1000.0f / f,
                  rendering ? "2 cores" : "1 core", dmaSend ? "DMA" : "GFX", photoInfo, (unsigned)cpuMhz,
                  battery.percent);
    frameStats = FrameStats();
    loops = 0; fpsT = now;
  }
}

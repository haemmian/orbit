// CatFace - Orbit's screen becomes a cat's face that reacts to you.
//   - Eyes follow gravity: tilt Orbit and the cat looks "down".
//   - Moods: blinks; slow, sleepy blinks when left alone; dizzy spiral eyes
//     when shaken; annoyed when held upside down; happy when picked up again.
//   - Pet it: stroke the screen -> eyes close, it purrs, hearts float up.
//   - Falls asleep: zzz and dimmed screen, later the screen switches off.
//     Move it to wake it up.
//   - Hears you: a clap or loud sound -> wide eyes, ears twitch.
//
// Board: Waveshare ESP32-S3-Touch-AMOLED-1.75. Same Arduino setup as WaterPuck
// (esp32 core 3.3.13, "GFX Library for Arduino" 1.6.x), plus the library
// "SensorLib" by Lewis He (0.3.x) for the touch chip.
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include "TouchDrvCSTXXX.hpp"
#include "qmi8658.h"
#include "face.h"
#include "audio.h"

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

constexpr uint8_t BRIGHTNESS = 200;      // 0..255
constexpr uint8_t ASLEEP_BRIGHTNESS = 45;
constexpr uint32_t SLEEPY_AFTER_S = 20;  // left alone this long -> slow blinks
constexpr uint32_t ASLEEP_AFTER_S = 90;  // -> eyes closed, zzz, dim
constexpr uint32_t OFF_AFTER_S = 300;    // -> screen off (AMOLED pixels and battery)
constexpr uint32_t HAPPY_AFTER_S = 45;   // picked up after being still this long -> happy
constexpr float WAKE_G = 0.06f;          // how much movement counts as "moved"
constexpr float SHAKE_G = 0.45f;         // average jolt that makes it dizzy

// Motion sensor axes relative to the screen (copied from WaterPuck, already
// checked on this board).
constexpr int SCREEN_X_AXIS = 1, SCREEN_X_SIGN = +1;
constexpr int SCREEN_Y_AXIS = 0, SCREEN_Y_SIGN = -1;

// ---- Hardware ---------------------------------------------------------------
Arduino_DataBus* bus = new Arduino_ESP32QSPI(PIN_QSPI_CS, PIN_QSPI_CLK,
    PIN_QSPI_D0, PIN_QSPI_D1, PIN_QSPI_D2, PIN_QSPI_D3);
Arduino_CO5300* gfx = new Arduino_CO5300(bus, PIN_AMOLED_RST, 0, cat::N, cat::N, 6, 0, 0, 0);

// The frame is drawn in horizontal strips into a small buffer, then pushed.
constexpr int STRIP = 34;                // rows per push; must be even for this panel
static uint16_t stripBuf[cat::N * STRIP];   // ~31 KB in fast internal RAM

Qmi8658 imu;
TouchDrvCST92xx touch;
bool touchOk = false;
cat::Colors colors;

// ---- State ------------------------------------------------------------------
float gx = 0, gy = 1, lastGx = 0, lastGy = 1;   // gravity on the screen, smoothed
float faceGx = 0, faceGy = 1;                   // the same, in face coordinates
float shake = 0;
float lookX = 0, lookY = 0, lookVX = 0, lookVY = 0;
uint32_t lastUs = 0, lastActiveMs = 0;
uint32_t dizzyUntil = 0, petUntil = 0, startleUntil = 0, annoyedUntil = 0, happyUntil = 0;
uint32_t upsideSinceMs = 0;
uint32_t nextBlinkMs = 0, blinkStartMs = 0, startleStartMs = 0;
uint32_t slashStartMs = 0xFFFF0000;   // far in the past: no slash at boot
uint32_t lastHeartMs = 0;
bool touching = false;
uint32_t touchStartMs = 0, lastTouchMs = 0;
float touchX = 0, touchY = 0, strokeDist = 0;
cat::Heart hearts[cat::FaceState::MAX_HEARTS];
int nHearts = 0;

enum class Mood { Normal, Sleepy, Asleep, Happy, Annoyed, Startled, Pet, Dizzy };
Mood mood = Mood::Normal, lastMood = Mood::Normal;
enum { AWAKE, OFF } power = AWAKE;

static bool before(uint32_t now, uint32_t until) { return (int32_t)(until - now) > 0; }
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

void drawFrame(const cat::FaceState& s) {
  cat::Strip strip{stripBuf};
  for (int y = 0; y < cat::N; y += STRIP) {
    int rows = min(STRIP, cat::N - y);
    for (int i = 0; i < cat::N * rows; i++) stripBuf[i] = colors.bg;
    cat::Pen<cat::Strip> pen{&strip, FACE_ROTATION, y, y + rows};
    cat::drawFace(pen, s, colors);
    gfx->draw16bitRGBBitmap(0, y, stripBuf, cat::N, rows);
  }
}

void wakeUp(uint32_t now) {
  if (power == OFF) {
    power = AWAKE;
    imu.lowPower(false);
    audio::enabled = true;
  }
  gfx->setBrightness(BRIGHTNESS);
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

  // Any movement counts as attention.
  if (fabsf(gx - lastGx) + fabsf(gy - lastGy) > WAKE_G) {
    lastGx = gx; lastGy = gy;
    if ((now - lastActiveMs) / 1000 >= HAPPY_AFTER_S) { happyUntil = now + 2600; audio::chirp(); }
    lastActiveMs = now;
    if (power == OFF) wakeUp(now);
  }
}

void readTouch(uint32_t now) {
  if (!touchOk) return;
  int16_t tx[1], ty[1];
  if (touch.getPoint(tx, ty, 1) > 0) {
    float fx, fy;
    screenPointToFace(tx[0], ty[0], fx, fy);
    if (!touching) {
      touching = true; touchStartMs = now; strokeDist = 0;
    } else {
      strokeDist += hypotf(fx - touchX, fy - touchY);
    }
    touchX = fx; touchY = fy;
    lastTouchMs = now;
    if ((now - lastActiveMs) / 1000 >= HAPPY_AFTER_S) audio::chirp();
    lastActiveMs = now;
    if (power == OFF) wakeUp(now);
  } else if (touching && now - lastTouchMs > 200) {
    touching = false;
  }
  if (touching && (strokeDist > 50 || now - touchStartMs > 700)) petUntil = now + 1500;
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
  Serial.begin(115200);

  if (!gfx->begin(80000000)) Serial.println("Display did not start.");
  gfx->fillScreen(0x0000);
  gfx->setBrightness(BRIGHTNESS);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  if (imu.begin()) Serial.printf("QMI8658 found at 0x%02X\n", imu.addr);
  else Serial.println("QMI8658 not found.");

  touch.setPins(PIN_TP_RST, PIN_TP_INT);
  touchOk = touch.begin(Wire, CST92XX_SLAVE_ADDRESS, PIN_I2C_SDA, PIN_I2C_SCL);
  if (touchOk) {
    touch.setMaxCoordinates(cat::N, cat::N);
    touch.setMirrorXY(true, true);
    Serial.println("Touch ok");
  } else {
    Serial.println("Touch chip not found (petting off).");
  }
  Wire.setClock(400000);

  audio::begin();

  lastUs = micros();
  lastActiveMs = millis();
  nextBlinkMs = millis() + 2000;
}

void loop() {
  uint32_t nowUs = micros();
  float dt = (nowUs - lastUs) * 1e-6f;
  if (dt > 0.1f) dt = 0.1f;
  lastUs = nowUs;
  uint32_t now = millis();

  readMotion(now, dt);
  readTouch(now);
  if (audio::takeLoud() && power == AWAKE) {
    startleUntil = now + 1600; startleStartMs = now;
    lastActiveMs = now;
  }

  // ---- Power: screen off after a long rest, check 10x a second for movement.
  uint32_t still = (now - lastActiveMs) / 1000;
  if (power == AWAKE && still >= OFF_AFTER_S) {
    power = OFF;
    gfx->setBrightness(0);
    gfx->fillScreen(0x0000);
    imu.lowPower(true);
    audio::enabled = false;
    audio::purr = false;
  }
  if (power == OFF) { delay(100); return; }

  // ---- Pick the mood (most important first)
  if (before(now, dizzyUntil)) mood = Mood::Dizzy;
  else if (before(now, petUntil)) mood = Mood::Pet;
  else if (before(now, startleUntil)) mood = Mood::Startled;
  else if (before(now, annoyedUntil)) mood = Mood::Annoyed;
  else if (before(now, happyUntil)) mood = Mood::Happy;
  else if (still >= ASLEEP_AFTER_S) mood = Mood::Asleep;
  else if (still >= SLEEPY_AFTER_S) mood = Mood::Sleepy;
  else mood = Mood::Normal;

  if (mood != lastMood) {
    if (mood == Mood::Dizzy || mood == Mood::Annoyed || mood == Mood::Happy ||
        mood == Mood::Startled)
      slashStartMs = now;
    if (mood == Mood::Asleep) gfx->setBrightness(ASLEEP_BRIGHTNESS);
    if (lastMood == Mood::Asleep) gfx->setBrightness(BRIGHTNESS);
    Serial.printf("mood %d\n", (int)mood);
    lastMood = mood;
  }
  audio::purr = mood == Mood::Pet;

  // ---- Pupils: springy chase of "down", so they lag and wobble a little.
  {
    float tx = faceGx, ty = faceGy, m = sqrtf(tx * tx + ty * ty);
    if (m > 1) { tx /= m; ty /= m; }
    const float w = 6.2831853f * 2.2f, damp = 0.35f;
    lookVX += (w * w * (tx - lookX) - 2 * damp * w * lookVX) * dt;
    lookVY += (w * w * (ty - lookY) - 2 * damp * w * lookVY) * dt;
    lookX += lookVX * dt; lookY += lookVY * dt;
  }

  // ---- Blinks: quick ones when awake, slow ones when sleepy.
  float lid = 0;
  bool sleepy = mood == Mood::Sleepy;
  uint32_t blinkLen = sleepy ? 1100 : 170;
  if (!blinkStartMs && now >= nextBlinkMs) blinkStartMs = now;
  if (blinkStartMs) {
    uint32_t t = now - blinkStartMs;
    if (t < blinkLen) {
      lid = sinf(3.14159f * t / blinkLen);
    } else {
      blinkStartMs = 0;
      nextBlinkMs = now + (uint32_t)(sleepy ? frand(3500, 6500) : frand(2200, 6000));
    }
  }
  if (sleepy) lid = 0.48f + 0.52f * lid;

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
    default: break;
  }
  if (now - slashStartMs < 350) s.slash = (now - slashStartMs) / 350.0f;

  updateHearts(now, dt, mood == Mood::Pet);
  for (int i = 0; i < nHearts; i++) s.hearts[i] = hearts[i];
  s.nHearts = nHearts;

  drawFrame(s);
  if (mood == Mood::Asleep) delay(40);   // slower frames while asleep, saves battery

  static uint32_t frames = 0, fpsT = 0;
  frames++;
  if (now - fpsT > 5000) {
    Serial.printf("%.1f fps\n", frames * 1000.0f / (now - fpsT));
    frames = 0; fpsT = now;
  }
}

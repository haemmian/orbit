// photo.h - a photo from the phone app, shown round and slowly turning
// (see protocol/BLE.md, "Photo").
//
// The app cuts the part of the picture the person chose to a 464 x 464 JPEG and
// writes it to the PHOTO characteristic in pieces (same B / D / E framing as
// the music cover). Orbit decodes it into PSRAM, shows it, and keeps the JPEG
// in its flash (FFat), so the photo is still there after a restart. The photo
// never leaves the phone and Orbit.
//
// Threading: the Bluetooth task only copies bytes in (onData). Decoding,
// saving and everything the screen uses happen in photo::loop() on the main loop.
#pragma once
#include <Arduino.h>
#include <FFat.h>
#include "jpeg_decoder.h"   // esp_jpeg, part of the esp32 Arduino core
#include "photo_ui.h"

namespace photo {

constexpr uint32_t JPG_MAX = 160 * 1024;   // a 464 x 464 photo at quality 85 is ~40-90 KB
const char* FILE_NAME = "/photo.jpg";

uint16_t* img = nullptr;     // decoded photo shown on the screen (PSRAM)
bool have = false;           // a photo is ready to show
uint32_t shownKey = 0;       // key of the photo shown (STATUS "pho"), 0 = none
const char* err = nullptr;   // why the last photo did not arrive (STATUS "phoerr")
uint8_t spin = cat::SPIN_SLOW;
float angle = 0;             // current turn, radians
bool changed = false;        // shownKey or err changed: tell the phone at once

// ---- In from the Bluetooth task ---------------------------------------------
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
uint8_t* jpg = nullptr;      // photo as it arrives (PSRAM)
uint32_t jpgKey = 0, jpgLen = 0, jpgGot = 0;
volatile bool jpgReady = false;
volatile const char* rxErr = nullptr;
volatile bool rxStarted = false;   // a new photo began: forget the last error

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

bool decode(uint32_t len) {
  esp_jpeg_image_cfg_t cfg = {};
  cfg.indata = jpg;
  cfg.indata_size = len;
  cfg.outbuf = (uint8_t*)img;
  cfg.outbuf_size = cat::PHOTO_N * cat::PHOTO_N * 2;
  cfg.out_format = JPEG_IMAGE_FORMAT_RGB565;
  cfg.out_scale = JPEG_IMAGE_SCALE_0;
  esp_jpeg_image_output_t info = {};
  if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK || info.width != cat::PHOTO_N ||
      info.height != cat::PHOTO_N) {
    Serial.printf("photo: %dx%d, want %d\n", info.width, info.height, cat::PHOTO_N);
    return false;
  }
  return esp_jpeg_decode(&cfg, &info) == ESP_OK;
}

// Mount the flash file system. Formats it only when asked (the first save):
// formatting takes a few seconds, so never at start-up.
bool mount(bool formatIfNeeded) {
  static bool mounted = false;
  if (!mounted) mounted = FFat.begin(false);
  if (!mounted && formatIfNeeded) mounted = FFat.begin(true);
  return mounted;
}

// Once, in setup(): the saved photo comes back. `key` and `spinMode` are from Preferences.
void begin(uint32_t key, uint8_t spinMode) {
  spin = spinMode <= cat::SPIN_UPRIGHT ? spinMode : cat::SPIN_SLOW;
  img = (uint16_t*)heap_caps_malloc(cat::PHOTO_N * cat::PHOTO_N * 2, MALLOC_CAP_SPIRAM);
  jpg = (uint8_t*)heap_caps_malloc(JPG_MAX, MALLOC_CAP_SPIRAM);
  if (!img || !jpg) { Serial.println("photo: no PSRAM"); return; }
  if (!key || !mount(false) || !FFat.exists(FILE_NAME)) return;
  File f = FFat.open(FILE_NAME, "r");
  if (!f) return;
  uint32_t n = f.size();
  bool ok = n > 0 && n <= JPG_MAX && f.read(jpg, n) == n;
  f.close();
  if (ok && decode(n)) { have = true; shownKey = key; }
  Serial.printf("photo: saved one %s\n", have ? "loaded" : "unreadable");
}

// PHOTO write: 'B' key len (begin) | 'D' offset data... | 'E' key (end). Little endian.
void onData(const uint8_t* d, size_t n) {
  if (!jpg || n < 5) return;
  portENTER_CRITICAL(&mux);
  if (d[0] == 'B' && n >= 9) {
    if (!jpgReady) {   // the last photo is still being decoded: drop this one
      jpgKey = rd32(d + 1);
      jpgLen = rd32(d + 5);
      jpgGot = 0;
      rxErr = nullptr;
      rxStarted = true;
      if (jpgLen > JPG_MAX) { jpgLen = 0; rxErr = "size"; }
    } else {
      rxErr = "busy";
    }
  } else if (d[0] == 'D' && jpgLen && !jpgReady) {
    uint32_t off = rd32(d + 1);
    size_t len = n - 5;
    if (off == jpgGot && off + len <= jpgLen) {
      memcpy(jpg + off, d + 5, len);
      jpgGot += len;
    }
  } else if (d[0] == 'E' && !jpgReady) {
    if (jpgLen && rd32(d + 1) == jpgKey && jpgGot == jpgLen) jpgReady = true;
    else { jpgLen = 0; rxErr = "data"; }   // a piece went missing: the app sends it again
  }
  portEXIT_CRITICAL(&mux);
}

void save(uint32_t len) {
  if (!mount(true)) { Serial.println("photo: no flash file system"); return; }
  File f = FFat.open(FILE_NAME, "w");
  if (!f) return;
  size_t w = f.write(jpg, len);
  f.close();
  Serial.printf("photo: saved %u of %u bytes\n", (unsigned)w, (unsigned)len);
}

// Remove the photo (COMMAND photo=0).
void clear() {
  have = false;
  shownKey = 0;
  err = nullptr;
  if (mount(false)) FFat.remove(FILE_NAME);
}

// Every loop() pass. Returns true when a new photo just arrived (show it).
// The caller saves shownKey in Preferences.
bool loop() {
  if (rxStarted) { rxStarted = false; if (err) { err = nullptr; changed = true; } }
  if (rxErr && rxErr != err) { err = (const char*)rxErr; changed = true; }
  if (!jpgReady) return false;
  uint32_t t0 = millis();
  const uint32_t len = jpgLen, key = jpgKey;
  const bool ok = img && decode(len);
  Serial.printf("photo: %u bytes %s in %u ms\n", (unsigned)len, ok ? "ok" : "bad",
                (unsigned)(millis() - t0));
  if (ok) {
    have = true;
    shownKey = key;
    err = nullptr;
    angle = 0;
    save(len);
  } else {
    err = "jpeg";
  }
  changed = true;
  portENTER_CRITICAL(&mux);
  jpgReady = false;
  jpgLen = 0;
  rxErr = nullptr;
  portEXIT_CRITICAL(&mux);
  return ok;
}

// True once after the photo or its error changed (the caller notifies STATUS).
bool takeChanged() {
  bool c = changed;
  changed = false;
  return c;
}

// Turn a picture on (the photo, and the song cover too). dt in seconds;
// (gx, gy) is gravity on the face, for "upright". Returns true when the angle
// changed enough to be worth a new frame.
bool turnAngle(uint8_t mode, float& ang, float& drawnAngle, float dt, float gx, float gy) {
  if (mode >= cat::SPIN_SLOW && mode <= cat::SPIN_FAST) {
    ang += cat::SPIN_RAD_S[mode] * dt;
    if (ang > 6.2831853f) ang -= 6.2831853f;
  } else if (mode == cat::SPIN_UPRIGHT) {
    // The picture's "down" follows gravity, so it stays upright however Orbit hangs.
    // Lying flat (little gravity in the screen's plane): keep the last angle.
    if (gx * gx + gy * gy > 0.09f) {
      float want = atan2f(-gx, gy);
      float d = want - ang;
      while (d > 3.14159265f) d -= 6.2831853f;
      while (d < -3.14159265f) d += 6.2831853f;
      ang += d * fminf(1.f, dt * 6.f);   // smooth, a little lag like the eyes
    }
  }
  float diff = fabsf(ang - drawnAngle);
  if (diff > 0.0005f) { drawnAngle = ang; return true; }   // ~0.1 px at the rim
  return false;
}

bool turn(float dt, float gx, float gy) {
  static float drawnAngle = 1e9f;
  return turnAngle(spin, angle, drawnAngle, dt, gx, gy);
}

}  // namespace photo

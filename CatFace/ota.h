// ota.h - wireless firmware updates from the phone app, over Bluetooth.
// Protocol: protocol/BLE.md ("Firmware update"). Transport lives in ble.h.
//
// Why a failed update can't break Orbit:
//  - Orbit has two app slots (partition scheme app3M_fat9M_16MB: ota_0 + ota_1).
//    The new version is written into the slot that is NOT running. Orbit only
//    switches to it after the whole file arrived and its checksum (MD5 from the
//    app, plus the image's own SHA-256) is right. If the phone walks away, the
//    battery dies or anything else goes wrong before that, the old version
//    simply keeps running; the half-written slot is never started.
//  - After the switch, the new version is "on trial" (ESP-IDF app rollback, on
//    in the esp32 core's bootloader). It must run well for CONFIRM_AFTER_MS
//    (display and Bluetooth up, main loop running) and then confirms itself.
//    If it crashes, hangs (watchdog) or restarts before that, the bootloader
//    goes back to the previous version on the next start. A safety timer
//    also forces that if the new version never confirms within TRIAL_MAX_MS.
//
// Threading: Bluetooth writes arrive in the NimBLE task (onData). They only copy
// into a buffer; flash is written on the main loop (loop()), one window at a
// time. The app sends the next window only after Orbit reported the last one,
// so the buffer is never written from both sides at once.
#pragma once
#include <Arduino.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include "version.h"

// The core asks this at start: true = "the app confirms new versions itself".
// Without it, a new version would count as good the moment it starts.
extern "C" bool verifyRollbackLater() { return true; }

namespace ota {

constexpr size_t WINDOW = 16384;              // bytes the app sends between acks
constexpr uint32_t DATA_TIMEOUT_MS = 20000;   // no data this long: give up
constexpr uint32_t CONFIRM_AFTER_MS = 20000;  // a new version must run this long
constexpr uint64_t TRIAL_MAX_MS = 120000;     // ...and confirm within this, or roll back

enum State : int { IDLE = 0, RECEIVING = 1, DONE = 2, FAILED = -1 };

volatile int state = IDLE;
const char* err = nullptr;          // why the last update failed
uint32_t total = 0;                  // size of the new firmware
volatile uint32_t got = 0;           // bytes written to flash
uint16_t owner = 0xffff;             // the phone connection doing the update
uint8_t* buf = nullptr;
volatile size_t bufLen = 0;
volatile bool windowFull = false, overflow = false, ownerLost = false;
volatile uint32_t lastDataMs = 0;
volatile bool changed = false;       // ble.h should notify the phone
uint32_t restartAtMs = 0;

bool onTrial = false;                // this version was just installed, not confirmed yet
bool justUpdated = false;            // confirmed this run: show a happy cat once
esp_timer_handle_t trialTimer = nullptr;

bool busy() { return state == RECEIVING || state == DONE; }
int percent() { return total ? (int)((uint64_t)got * 100 / total) : 0; }

void freeBuf() {
  free(buf);
  buf = nullptr;
  bufLen = 0;
  windowFull = overflow = ownerLost = false;
}

void fail(const char* why) {
  if (state == RECEIVING) Update.abort();
  freeBuf();
  err = why;
  state = FAILED;
  owner = 0xffff;
  changed = true;
  Serial.printf("ota: failed (%s) at %u of %u\n", why, (unsigned)got, (unsigned)total);
}

// ---- called from ble.h (main loop) -------------------------------------------

// "ota=begin,<size>,<md5 hex>". Returns nullptr when started, else an error word.
const char* begin(uint16_t handle, uint32_t size, const String& md5) {
  if (busy()) return "busy";
  if (onTrial) return "trial";       // let the last update confirm itself first
  err = nullptr;
  got = 0;
  total = size;
  if (md5.length() != 32) return "md5";
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  if (!next || size < 100000 || size > next->size) return "size";
  buf = (uint8_t*)malloc(WINDOW);
  if (!buf) return "memory";
  if (!Update.begin(size, U_FLASH)) { freeBuf(); return "flash"; }
  Update.setMD5(md5.c_str());
  owner = handle;
  lastDataMs = millis();
  state = RECEIVING;
  changed = true;
  Serial.printf("ota: receiving %u bytes into %s\n", (unsigned)size, next->label);
  return nullptr;
}

// "ota=end": all bytes are there; check and switch over.
void end() {
  if (state != RECEIVING) return;
  if (got != total) { fail("short"); return; }
  if (!Update.end()) {                      // checks MD5 and the image, sets the boot slot
    Serial.printf("ota: end: %s\n", Update.errorString());
    Update.abort();
    freeBuf();
    err = "check";
    state = FAILED;
    owner = 0xffff;
    changed = true;
    return;
  }
  freeBuf();
  state = DONE;
  changed = true;
  restartAtMs = millis() + 2500;            // time to tell the phone, then restart
  Serial.println("ota: done, restarting into the new version");
}

void cancel() { if (state == RECEIVING) fail("cancel"); }

// ---- called from the Bluetooth task -------------------------------------------

void onData(uint16_t handle, const uint8_t* data, size_t len) {
  if (state != RECEIVING || handle != owner) return;
  if (windowFull || bufLen + len > WINDOW || got + bufLen + len > total) { overflow = true; return; }
  memcpy(buf + bufLen, data, len);
  bufLen += len;
  lastDataMs = millis();
  if (bufLen == WINDOW || got + bufLen == total) windowFull = true;
}

void onDisconnect(uint16_t handle) {
  if (state == RECEIVING && handle == owner) ownerLost = true;
}

// ---- main loop ------------------------------------------------------------------

void trialExpired(void*) {
  // The new version never said it is fine: go back to the old one.
  esp_ota_mark_app_invalid_rollback_and_reboot();
}

// Once, early in setup().
// Why the chip last restarted (esp_reset_reason_t). After a rolled-back update
// this is how the new version ended, e.g. 4 = crash (panic), 5/6/7 = watchdog,
// 9 = brownout. The app shows it next to "went back to the old version".
int lastReset = 0;
bool rolledBack = false;   // the other slot holds a version that failed its trial

void checkBoot() {
  Serial.printf("firmware %s (build %d)\n", ORBIT_FW_VERSION, ORBIT_FW_BUILD);
  lastReset = (int)esp_reset_reason();
  const esp_partition_t* bad = esp_ota_get_last_invalid_partition();
  rolledBack = bad != nullptr;
  Serial.printf("reset reason %d%s\n", lastReset, rolledBack ? ", the other version failed its trial" : "");
  const esp_partition_t* running = esp_ota_get_running_partition();
  esp_ota_img_states_t st;
  if (running && esp_ota_get_state_partition(running, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
    onTrial = true;
    esp_timer_create_args_t a = {};
    a.callback = trialExpired;
    a.name = "ota-trial";
    if (esp_timer_create(&a, &trialTimer) == ESP_OK) esp_timer_start_once(trialTimer, TRIAL_MAX_MS * 1000ULL);
    Serial.printf("ota: new version on trial in %s\n", running->label);
  }
}

// Every loop() pass. healthy = display and Bluetooth started fine.
void loop(bool healthy) {
  if (onTrial && healthy && millis() > CONFIRM_AFTER_MS) {
    esp_ota_mark_app_valid_cancel_rollback();
    if (trialTimer) esp_timer_stop(trialTimer);
    onTrial = false;
    justUpdated = true;
    changed = true;
    Serial.println("ota: new version confirmed");
  }

  if (state == RECEIVING) {
    if (ownerLost) { fail("lost"); return; }
    if (overflow) { fail("data"); return; }
    if (windowFull) {
      size_t n = bufLen;
      if (Update.write(buf, n) != n) { fail("flash"); return; }
      got += n;
      bufLen = 0;
      windowFull = false;
      changed = true;                       // = ack: the app sends the next window
    } else if (millis() - lastDataMs > DATA_TIMEOUT_MS) {
      fail("timeout");
      return;
    }
  }
  if (state == DONE && (int32_t)(millis() - restartAtMs) > 0) ESP.restart();
}

bool takeChanged() { bool c = changed; changed = false; return c; }
bool takeJustUpdated() { bool u = justUpdated; justUpdated = false; return u; }

}  // namespace ota

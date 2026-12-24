// ams.h - Apple Media Service: an iPhone tells Orbit what it is playing (any
// app, YouTube Music too) and takes play / pause / skip / back from Orbit.
// Apple's spec: "Apple Media Service Reference" (developer.apple.com).
//
// How it works here: the iPhone's Orbit app connects as usual. Once it typed
// the PIN, Orbit looks for Apple's media service on that phone. Android phones
// don't have it, so nothing else happens there. On an iPhone, Orbit asks to
// pair (the iPhone shows "Pair with Orbit-Cat?" once), then subscribes to the
// song and play state. There is no cover in AMS: Orbit shows a note instead.
//
// The slow parts (finding the service, pairing) run in their own small task so
// the cat keeps drawing meanwhile.
#pragma once
#include <Arduino.h>
#include <NimBLEDevice.h>
#include "music.h"

namespace ams {

const NimBLEUUID SERVICE("89D3502B-0F36-433A-8EF4-C502AD55F8DC");
const NimBLEUUID REMOTE_COMMAND("9B3C81D8-57B1-4A8A-B8DF-0E56F7CA51C2");
const NimBLEUUID ENTITY_UPDATE("2F7CABCE-808D-411F-9A0C-BB92BA96C102");

enum : uint8_t { ENTITY_PLAYER = 0, ENTITY_QUEUE = 1, ENTITY_TRACK = 2 };
enum : uint8_t { PLAYER_NAME = 0, PLAYER_PLAYBACK_INFO = 1 };
enum : uint8_t { TRACK_ARTIST = 0, TRACK_ALBUM = 1, TRACK_TITLE = 2 };
enum : uint8_t { CMD_PLAY = 0, CMD_PAUSE = 1, CMD_TOGGLE = 2, CMD_NEXT = 3, CMD_PREVIOUS = 4 };

TaskHandle_t task = nullptr;
// Wakes the task. NOT the task's own notification: NimBLE waits for its replies
// with that notification (NimBLEUtils::taskWait), so a xTaskNotifyGive() from
// here woke a pending discovery early, its stack data went away, and the reply
// that came a moment later crashed in characteristicDiscCB (24 Dec, a second
// "unlocked" while the iPhone was pairing).
SemaphoreHandle_t wake = nullptr;
volatile uint16_t busyHandle = 0xffff;   // setup() runs for this link right now
volatile uint16_t wantHandle = 0xffff;   // set by setupOn(), taken by the task
volatile uint16_t activeHandle = 0xffff; // iPhone with AMS subscribed
volatile int8_t wantCommand = -1;        // button press waiting for the task
NimBLERemoteCharacteristic* remoteCommand = nullptr;

// Latest values, written in the Bluetooth task, read by poll() on the main loop
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
char title[120] = "", artist[90] = "";
int8_t state = -1;
volatile bool dirty = false;

void onEntityUpdate(NimBLERemoteCharacteristic*, uint8_t* d, size_t n, bool) {
  if (n < 3) return;
  const uint8_t entity = d[0], attr = d[1];
  char v[120];
  size_t len = min(n - 3, sizeof v - 1);
  memcpy(v, d + 3, len);
  v[len] = 0;
  portENTER_CRITICAL(&mux);
  if (entity == ENTITY_TRACK && attr == TRACK_TITLE) strlcpy(title, v, sizeof title);
  if (entity == ENTITY_TRACK && attr == TRACK_ARTIST) strlcpy(artist, v, sizeof artist);
  if (entity == ENTITY_PLAYER && attr == PLAYER_PLAYBACK_INFO) {
    // "state,rate,elapsed": 0 paused, 1 playing, 2 rewinding, 3 fast-forwarding; "" = no player
    state = len == 0 ? -1 : (v[0] == '0' ? 0 : 1);
  }
  dirty = true;
  portEXIT_CRITICAL(&mux);
}

bool encrypted(uint16_t h) {
  NimBLEServer* s = NimBLEDevice::getServer();
  if (!s) return false;
  NimBLEConnInfo info = s->getPeerInfoByHandle(h);
  return info.getConnHandle() == h && info.isEncrypted();
}

bool connected(uint16_t h) {
  NimBLEServer* s = NimBLEDevice::getServer();
  return s && s->getPeerInfoByHandle(h).getConnHandle() == h;
}

void setup(uint16_t h) {
  // NimBLE's server has ONE client object, and getClient() throws away what it
  // found on the last phone. So never while another iPhone is in use: that
  // would pull the media service out from under it.
  if (activeHandle != 0xffff && connected(activeHandle)) {
    Serial.printf("ams: link %u skipped, link %u already has the iPhone\n", h, activeHandle);
    return;
  }
  NimBLEServer* server = NimBLEDevice::getServer();
  NimBLEClient* client = server && connected(h) ? server->getClient(h) : nullptr;
  if (!client) return;
  NimBLERemoteService* svc = client->getService(SERVICE);
  if (!connected(h)) { Serial.println("ams: phone gone while looking"); return; }
  if (!svc) { Serial.println("ams: not an iPhone (no media service)"); return; }
  Serial.println("ams: iPhone found, pairing");
  // The iPhone shows "Pair with Orbit-Cat?" the first time. Give it time.
  if (!encrypted(h)) {
    NimBLEDevice::startSecurity(h);
    for (int i = 0; i < 300 && !encrypted(h); i++) {
      if (wantHandle != 0xffff && wantHandle != h) return;   // a newer request
      delay(100);
    }
    if (!encrypted(h)) { Serial.println("ams: not paired"); return; }
  }
  NimBLERemoteCharacteristic* eu = svc->getCharacteristic(ENTITY_UPDATE);
  if (!connected(h)) { Serial.println("ams: phone gone while looking"); return; }
  NimBLERemoteCharacteristic* rc = svc->getCharacteristic(REMOTE_COMMAND);
  if (!connected(h)) { Serial.println("ams: phone gone while looking"); return; }
  if (!eu || !rc) { Serial.println("ams: media service incomplete"); return; }
  if (!eu->subscribe(true, onEntityUpdate)) { Serial.println("ams: subscribe failed"); return; }
  const uint8_t track[] = {ENTITY_TRACK, TRACK_ARTIST, TRACK_TITLE};
  const uint8_t player[] = {ENTITY_PLAYER, PLAYER_PLAYBACK_INFO};
  eu->writeValue(track, sizeof track, true);
  eu->writeValue(player, sizeof player, true);
  rc->subscribe(true, nullptr);   // the iPhone wants this before it takes commands
  remoteCommand = rc;
  activeHandle = h;
  Serial.println("ams: ready");
}

void taskMain(void*) {
  for (;;) {
    xSemaphoreTake(wake, portMAX_DELAY);
    uint16_t h = wantHandle;
    wantHandle = 0xffff;
    if (h != 0xffff && activeHandle != h) {
      busyHandle = h;
      setup(h);
      busyHandle = 0xffff;
    }
    int8_t c = wantCommand;
    wantCommand = -1;
    NimBLERemoteCharacteristic* rc = remoteCommand;
    if (c >= 0 && rc && activeHandle != 0xffff) {
      uint8_t b = (uint8_t)c;
      rc->writeValue(&b, 1, true);   // the iPhone only takes writes with response here
    }
  }
}

void begin() {
  // Bond (remember the iPhone), "just works" pairing: Orbit has no keyboard.
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  wake = xSemaphoreCreateBinary();
  if (!wake) return;
  xTaskCreatePinnedToCore(taskMain, "ams", 6144, nullptr, 1, &task, 0);
}

// A phone typed the PIN on this connection: see if it is an iPhone.
void setupOn(uint16_t h) {
  if (!task || h == activeHandle || h == busyHandle) return;   // already on it (a second unlock)
  wantHandle = h;
  xSemaphoreGive(wake);
}

// From the Bluetooth task when a connection closes.
void linkLost(uint16_t h) {
  if (h == activeHandle) { activeHandle = 0xffff; remoteCommand = nullptr; }
}

bool active() { return activeHandle != 0xffff; }

// Main loop: hand news to music.h.
void poll() {
  if (!dirty) return;
  char t[sizeof title], a[sizeof artist];
  int8_t s;
  portENTER_CRITICAL(&mux);
  memcpy(t, title, sizeof t);
  memcpy(a, artist, sizeof a);
  s = state;
  dirty = false;
  portEXIT_CRITICAL(&mux);
  music::set(music::Source::Apple, activeHandle, s, t, a, 0);
}

// A button on Orbit (main loop). The task sends it, so the cat never waits.
void press(music::Button b) {
  if (!active() || !task) return;
  wantCommand = b == music::BACK ? CMD_PREVIOUS : b == music::SKIP ? CMD_NEXT : CMD_TOGGLE;
  xSemaphoreGive(wake);
}

}  // namespace ams

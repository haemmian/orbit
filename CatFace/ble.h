// ble.h - Orbit's Bluetooth link to the phone app (protocol v1, see
// protocol/BLE.md). Drop-in replacement for web.h: it uses the same three
// hooks from CatFace.ino (appStatusJson, webSet, appSetTime), so the firmware
// only has to call ble::begin(), ble::loop(), ble::start() and ble::stop().
//
// Needs the NimBLE-Arduino library (2.x, Library Manager: "NimBLE-Arduino").
// It is much smaller than the ESP32's built-in BLE library.
//
// Power: advertise only while Orbit is awake (call ble::start() on wake and
// ble::stop() when the screen goes off). Advertising every ~0.6 s costs far
// less than the AMOLED; a connected, idle phone costs almost nothing.
//
// Threading: NimBLE callbacks run in the Bluetooth task. They only queue the
// command text; ble::loop() runs it on the main loop, so settings and the
// display are only ever touched from the main loop.
#pragma once
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <NimBLECppVersion.h>
// Orbit is tested with NimBLE-Arduino 2.6.1. 2.3.6 (used by CI up to 1.4) broke
// Orbit's memory at start-up: that is why the wireless update to 1.4 rolled back.
#if NIMBLE_CPP_VERSION_VAL(NIMBLE_CPP_VERSION_MAJOR, NIMBLE_CPP_VERSION_MINOR, NIMBLE_CPP_VERSION_PATCH) < NIMBLE_CPP_VERSION_VAL(2, 6, 1)
#error "Orbit needs NimBLE-Arduino 2.6.1 or newer (Library Manager)."
#endif
#include "ota.h"      // wireless firmware updates (data arrives here)
#include "music.h"   // songs from the phone (MUSIC / ART below)
#include "ams.h"     // songs from an iPhone itself (Apple Media Service)
#include "photo.h"   // round, turning photos from the phone (PHOTO below)

// Implemented in CatFace.ino
void appStatusJson(String& out);
bool appSet(const String& key, int value);
void appSetTime(int64_t unixSeconds, int offsetMinutes);
// nullptr if a firmware update may start now, else why not ("battery")
const char* otaBlocker();

namespace ble {

const char* NAME = "Orbit-Cat";
const char* SERVICE_UUID = "4f520001-3508-4858-912b-5322d6695a8f";
const char* STATUS_UUID = "4f520002-3508-4858-912b-5322d6695a8f";
const char* COMMAND_UUID = "4f520003-3508-4858-912b-5322d6695a8f";
const char* MUSIC_UUID = "4f520006-3508-4858-912b-5322d6695a8f";
const char* ART_UUID = "4f520007-3508-4858-912b-5322d6695a8f";
const char* PHOTO_UUID = "4f520008-3508-4858-912b-5322d6695a8f";   // photo JPEG pieces
// Right after waking up Orbit advertises fast for a while, so a phone that
// waits for it (the music link on Android) is back within a second or two.
constexpr uint32_t FAST_ADV_MS = 20000;
const char* OTA_UUID = "4f520004-3508-4858-912b-5322d6695a8f";   // firmware bytes
constexpr uint32_t NOTIFY_EVERY_MS = 5000;
constexpr int MAX_LINKS = 3;
// The code screen shows at most this long per app connection. After that the
// cat comes back and Orbit sleeps as usual, even if the phone stays connected.
constexpr uint32_t CODE_MAX_MS = 60000;

NimBLEServer* server = nullptr;
NimBLECharacteristic* statusChr = nullptr;
NimBLECharacteristic* musicChr = nullptr;
uint32_t fastUntil = 0;
bool fast = false;
String pin;
bool advertising = false;

// ---- per-connection state (Bluetooth task and main loop) --------------------
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
// appSince: when the Orbit app on this connection first read STATUS or wrote
// COMMAND (0 = not yet). A paired iPhone also connects by itself, without the
// app (for the music); such a bare connection never touches Orbit's
// characteristics and must not bring up the code screen.
struct Link { uint16_t handle = 0xffff; bool authed = false; const char* err = nullptr; uint32_t since = 0; uint32_t appSince = 0; };

Link links[MAX_LINKS];
// The app showed up on this connection (Bluetooth task).
void appSeen(uint16_t h) {
  portENTER_CRITICAL(&mux);
  bool first = false;
  for (auto& l : links) if (l.handle == h && !l.appSince) { l.appSince = millis() | 1; first = true; }
  portEXIT_CRITICAL(&mux);
  if (first) Serial.printf("ble: app on link %u\n", h);
}
char statusJson[360] = "{}";   // last authorised status, built on the main loop

// Commands waiting for the main loop
struct Cmd { uint16_t handle; char text[80]; };
Cmd queue[8];
volatile uint8_t qHead = 0, qTail = 0;

int wrongTries = 0;
volatile bool unlockedFlag = false;   // a phone just typed the right code
uint32_t lockUntil = 0, lastNotifyMs = 0;

Link* findLink(uint16_t h) {
  for (auto& l : links) if (l.handle == h) return &l;
  return nullptr;
}

// What this connection may see
void statusFor(const Link* l, String& out) {
  if (l && l->authed) {
    portENTER_CRITICAL(&mux);
    out = statusJson;
    portEXIT_CRITICAL(&mux);
    return;
  }
  out = "{\"v\":1,\"auth\":0";
  if (l && l->err) { out += ",\"err\":\""; out += l->err; out += "\""; }
  out += "}";
}

class ServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* s, NimBLEConnInfo& info) override {
    portENTER_CRITICAL(&mux);
    for (auto& l : links) if (l.handle == 0xffff) { l = Link(); l.handle = info.getConnHandle(); l.since = millis(); break; }
    portEXIT_CRITICAL(&mux);
    Serial.printf("ble: connect link %u (%s%s)\n", info.getConnHandle(), info.getAddress().toString().c_str(),
                  info.isBonded() ? ", paired" : "");
    // Relaxed connection interval (30-60 ms): plenty for settings, low power
    s->updateConnParams(info.getConnHandle(), 24, 48, 0, 400);
    if (s->getConnectedCount() < MAX_LINKS && advertising) NimBLEDevice::startAdvertising();
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo& info, int reason) override {
    Serial.printf("ble: disconnect link %u (reason 0x%x)\n", info.getConnHandle(), reason);
    ota::onDisconnect(info.getConnHandle());
    portENTER_CRITICAL(&mux);
    if (Link* l = findLink(info.getConnHandle())) *l = Link();
    portEXIT_CRITICAL(&mux);
    music::linkLost(info.getConnHandle());
    ams::linkLost(info.getConnHandle());
    if (advertising) NimBLEDevice::startAdvertising();
  }
};

class StatusCb : public NimBLECharacteristicCallbacks {
  void onRead(NimBLECharacteristic* c, NimBLEConnInfo& info) override {
    appSeen(info.getConnHandle());
    String s;
    portENTER_CRITICAL(&mux);
    Link copy = findLink(info.getConnHandle()) ? *findLink(info.getConnHandle()) : Link();
    portEXIT_CRITICAL(&mux);
    statusFor(&copy, s);
    c->setValue((const uint8_t*)s.c_str(), s.length());
  }
};

class CommandCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c, NimBLEConnInfo& info) override {
    appSeen(info.getConnHandle());
    std::string v = c->getValue();
    uint8_t next = (qHead + 1) % 8;
    if (next == qTail || v.empty()) return;   // queue full: drop
    Cmd& cmd = queue[qHead];
    cmd.handle = info.getConnHandle();
    size_t n = min(v.size(), sizeof cmd.text - 1);
    memcpy(cmd.text, v.data(), n);
    cmd.text[n] = 0;
    qHead = next;
  }
};

bool authed(uint16_t h) {
  portENTER_CRITICAL(&mux);
  Link* l = findLink(h);
  bool a = l && l->authed;
  portEXIT_CRITICAL(&mux);
  return a;
}

// MUSIC: the phone writes what it plays (text, see protocol/BLE.md)
class MusicCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c, NimBLEConnInfo& info) override {
    if (!authed(info.getConnHandle())) return;
    NimBLEAttValue v = c->getValue();
    music::onText(info.getConnHandle(), v.data(), v.size());
  }
};

// ART: the cover as a JPEG, in pieces
class ArtCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c, NimBLEConnInfo& info) override {
    // Never while a firmware update runs: the update gets Bluetooth to itself.
    if (ota::busy() || !authed(info.getConnHandle())) return;
    NimBLEAttValue v = c->getValue();
    music::onArt(v.data(), v.size());
  }
};

// PHOTO: a round photo as a JPEG, in pieces
class PhotoCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c, NimBLEConnInfo& info) override {
    if (ota::busy() || !authed(info.getConnHandle())) return;
    NimBLEAttValue v = c->getValue();
    photo::onData(v.data(), v.size());
  }
};

// Firmware bytes from the phone (write without response). Only an unlocked
// phone that started the update gets this far (ota::onData checks the owner).
class OtaCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c, NimBLEConnInfo& info) override {
    NimBLEAttValue v = c->getValue();
    ota::onData(info.getConnHandle(), v.data(), v.size());
  }
};

// Firmware fields for STATUS: version always, update progress while one runs.
void otaJson(String& out) {
  out += ",\"fw\":\"" ORBIT_FW_VERSION "\",\"fwb\":" + String(ORBIT_FW_BUILD);
  if (ota::onTrial) out += ",\"trial\":1";
  out += ",\"rst\":" + String(ota::lastReset);
  if (ota::rolledBack) out += ",\"rb\":1";
  if (ota::state != ota::IDLE) {
    out += ",\"ota\":" + String(ota::state) + ",\"got\":" + String((uint32_t)ota::got);
    if (ota::state == ota::FAILED && ota::err) { out += ",\"otaerr\":\""; out += ota::err; out += "\""; }
  }
}

// Photo fields for STATUS: which photo Orbit shows, how it turns, why the last one failed.
void photoJson(String& out) {
  out += ",\"pho\":" + String(photo::shownKey) + ",\"spin\":" + String(photo::spin);
  if (photo::err) { out += ",\"phoerr\":\""; out += photo::err; out += "\""; }
}

void refreshStatus() {
  String j;
  String full;
  if (ota::state == ota::RECEIVING) {
    // Short while an update runs: it is the "go on" signal for every window.
    full = "{\"v\":1,\"auth\":1";
    otaJson(full);
    full += "}";
  } else {
    appStatusJson(j);                     // {"percent":..,...}
    full = "{\"v\":1,\"auth\":1," + j.substring(1, j.length() - 1);
    otaJson(full);
    photoJson(full);
    full += "}";
  }
  portENTER_CRITICAL(&mux);
  strlcpy(statusJson, full.c_str(), sizeof statusJson);
  portEXIT_CRITICAL(&mux);
}

void notifyAll() {
  if (!server || !statusChr) return;
  refreshStatus();
  for (int i = 0; i < MAX_LINKS; i++) {
    portENTER_CRITICAL(&mux);
    Link l = links[i];
    portEXIT_CRITICAL(&mux);
    if (l.handle == 0xffff) continue;
    String s;
    statusFor(&l, s);
    statusChr->notify((const uint8_t*)s.c_str(), s.length(), l.handle);
  }
  lastNotifyMs = millis();
}

void runCommand(const Cmd& cmd) {
  String text = cmd.text;
  text.trim();
  int eq = text.indexOf('=');
  String key = eq < 0 ? text : text.substring(0, eq);
  String val = eq < 0 ? "" : text.substring(eq + 1);

  portENTER_CRITICAL(&mux);
  Link* l = findLink(cmd.handle);
  bool authed = l && l->authed;
  portEXIT_CRITICAL(&mux);
  if (!l) return;

  if (key == "pin") {
    // "pin=1020,q": the app's music link in the background, no happy chirp each time
    const bool quiet = val.endsWith(",q");
    if (quiet) val = val.substring(0, val.length() - 2);
    const char* err = nullptr;
    bool ok = false;
    if ((int32_t)(lockUntil - millis()) > 0) err = "wait";
    else if (val != pin) {
      err = "pin";
      if (++wrongTries >= 5) { wrongTries = 0; lockUntil = millis() + 30000; err = "wait"; }
    } else { ok = true; wrongTries = 0; if (!quiet) unlockedFlag = true; ams::setupOn(cmd.handle); }
    Serial.printf("ble: link %u %s\n", cmd.handle, ok ? "unlocked" : err);
    portENTER_CRITICAL(&mux);
    if ((l = findLink(cmd.handle))) { l->authed = ok; l->err = err; }
    portEXIT_CRITICAL(&mux);
  } else if (!authed) {
    return;
  } else if (key == "time") {
    int comma = val.indexOf(',');
    int64_t t = atoll(val.c_str());
    int offset = comma < 0 ? 0 : val.substring(comma + 1).toInt();
    if (t >= 1700000000LL) appSetTime(t, offset);
  } else if (key == "ota") {
    // ota=begin,<size>,<md5> | ota=end | ota=cancel
    if (val.startsWith("begin,")) {
      int c2 = val.indexOf(',', 6);
      uint32_t size = (uint32_t)atol(val.substring(6, c2 < 0 ? val.length() : c2).c_str());
      String md5 = c2 < 0 ? "" : val.substring(c2 + 1);
      const char* why = otaBlocker();
      if (!why) why = ota::begin(cmd.handle, size, md5);
      if (why && !ota::busy()) { ota::state = ota::FAILED; ota::err = why; }
      else server->updateConnParams(cmd.handle, 12, 24, 0, 400);   // 15-30 ms: faster transfer
    } else if (val == "end") {
      ota::end();
    } else if (val == "cancel") {
      ota::cancel();
    }
  } else if (key == "bye") {
    server->disconnect(cmd.handle);
    return;
  } else {
    appSet(key, val.toInt());
  }
  notifyAll();
}

void setFast(NimBLEAdvertising* adv) {   // ~25 ms: found almost at once
  adv->setMinInterval(32);
  adv->setMaxInterval(48);
  fast = true;
}
void setSlow(NimBLEAdvertising* adv) {   // 500-625 ms: saves power
  adv->setMinInterval(800);
  adv->setMaxInterval(1000);
  fast = false;
}

// Once, in setup(). Does not start advertising yet.
void begin(const String& pinCode) {
  pin = pinCode;
  NimBLEDevice::init(NAME);
  NimBLEDevice::setMTU(247);              // bigger packets for firmware updates
  NimBLEDevice::setPower(3);              // dBm; a phone is close by
  server = NimBLEDevice::createServer();
  server->setCallbacks(new ServerCb());
  server->advertiseOnDisconnect(false);   // we decide (only while awake)
  NimBLEService* svc = server->createService(SERVICE_UUID);
  statusChr = svc->createCharacteristic(STATUS_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  statusChr->setCallbacks(new StatusCb());
  statusChr->setValue("{\"v\":1,\"auth\":0}");
  NimBLECharacteristic* cmd = svc->createCharacteristic(COMMAND_UUID, NIMBLE_PROPERTY::WRITE);
  cmd->setCallbacks(new CommandCb());
  musicChr = svc->createCharacteristic(MUSIC_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::NOTIFY);
  musicChr->setCallbacks(new MusicCb());
  NimBLECharacteristic* art = svc->createCharacteristic(
      ART_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR, 512);
  art->setCallbacks(new ArtCb());
  NimBLECharacteristic* photoChr = svc->createCharacteristic(
      PHOTO_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR, 512);
  photoChr->setCallbacks(new PhotoCb());
  NimBLECharacteristic* otaChr = svc->createCharacteristic(OTA_UUID, NIMBLE_PROPERTY::WRITE_NR);
  otaChr->setCallbacks(new OtaCb());
  server->start();
  // Tell phones that remember Orbit's characteristics from another version (a
  // paired iPhone keeps that list) to read them again. NimBLE also delivers this
  // to paired phones that are not connected now, when they come back. Without
  // it, a phone can write to characteristics an older/newer version has
  // elsewhere, e.g. an update that stays at 0 %.
  server->sendServiceChangedIndication();

  // 128-bit service UUID in the advertisement, the name in the scan response
  // (both together would not fit in 31 bytes).
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  NimBLEAdvertisementData data, scan;
  data.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  data.addServiceUUID(SERVICE_UUID);
  scan.setName(NAME);
  adv->setAdvertisementData(data);
  adv->setScanResponseData(scan);
  setSlow(adv);
  ams::begin();
}

// Orbit is awake: let the phone find it.
void start() {
  if (!server || advertising) return;
  advertising = true;
  setFast(NimBLEDevice::getAdvertising());
  fastUntil = millis() + FAST_ADV_MS;
  NimBLEDevice::startAdvertising();
}

// Screen off: stop advertising and let go of the phone. The app reconnects
// by itself once Orbit wakes up again.
void stop() {
  if (!server || !advertising || ota::busy()) return;   // never in the middle of an update
  advertising = false;
  NimBLEDevice::stopAdvertising();
  for (auto& l : links) if (l.handle != 0xffff) server->disconnect(l.handle);
}

int phones() { return server ? server->getConnectedCount() : 0; }

// A phone has been connected for a moment but has not typed the code yet. Orbit
// then shows the code on its screen, so nobody has to look it up. (An app that
// already knows the code sends it at once, so the code never flashes up then.)
bool waitingForCode(uint32_t afterMs = 1500) {
  bool w = false;
  uint32_t now = millis();
  portENTER_CRITICAL(&mux);
  for (auto& l : links)
    if (l.handle != 0xffff && !l.authed && l.appSince && now - l.appSince > afterMs && now - l.appSince < CODE_MAX_MS) w = true;
  portEXIT_CRITICAL(&mux);
  return w;
}

// Why the waiting phone is not in yet: nullptr, "pin" (wrong code) or "wait".
const char* codeError() {
  const char* e = nullptr;
  portENTER_CRITICAL(&mux);
  for (auto& l : links) if (l.handle != 0xffff && !l.authed && l.err) e = l.err;
  portEXIT_CRITICAL(&mux);
  return e;
}

// True once after a phone typed the right code.
bool takeUnlocked() {
  bool u = unlockedFlag;
  unlockedFlag = false;
  return u;
}

// Every loop() pass.
void loop() {
  while (qTail != qHead) {
    Cmd c = queue[qTail];
    qTail = (qTail + 1) % 8;
    runCommand(c);
  }
  if (ota::takeChanged()) notifyAll();     // update progress = the app's go-ahead
  else if (phones() > 0 && millis() - lastNotifyMs > NOTIFY_EVERY_MS) notifyAll();
  if (fast && (int32_t)(millis() - fastUntil) > 0) {
    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    bool on = adv->isAdvertising();
    if (on) NimBLEDevice::stopAdvertising();
    setSlow(adv);
    if (on) NimBLEDevice::startAdvertising();
  }
  ams::poll();
  // iPhone song without a cover: ask the app to look one up (it answers on ART + MUSIC "c=")
  {
    char need[181];   // fits one notification at the iPhone's usual MTU (185)
    uint16_t h = music::sourceHandle;
    if (musicChr && h != 0xffff && music::takeNeedArt(need, sizeof need))
      musicChr->notify((const uint8_t*)need, strlen(need), h);
    // How the last cover went, so the iPhone app can send it again carefully
    if (const char* r = music::takeArtResult())
      if (musicChr && h != 0xffff) musicChr->notify((const uint8_t*)r, strlen(r), h);
  }
}

// A music button on Orbit: tell the phone the song came from.
void musicButton(music::Button b) {
  if (music::source == music::Source::Apple) { ams::press(b); return; }
  uint16_t h = music::sourceHandle;
  if (!musicChr || h == 0xffff) return;
  const char* t = b == music::BACK ? "btn=prev" : b == music::SKIP ? "btn=next" : "btn=toggle";
  musicChr->notify((const uint8_t*)t, strlen(t), h);
}

}  // namespace ble

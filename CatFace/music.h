// music.h - what the phone is playing: song, artist, play state and cover.
//
// Two ways in (see protocol/BLE.md, "Music"):
//   - Android: the Orbit app reads the music notification (YouTube Music or any
//     player) and writes the song to the MUSIC characteristic and the cover, as
//     a small JPEG, to the ART characteristic.
//   - iPhone: Orbit asks the iPhone itself through Apple Media Service (ams.h).
//     That gives the song and the buttons, but no cover. Orbit then asks the
//     iPhone app for one (MUSIC notify "need=art"); the app looks it up online by
//     title and artist and sends it to ART like Android does.
// Orbit's buttons go back the same way (MUSIC notify "btn=..." or AMS command).
//
// Threading: the Bluetooth task only copies bytes in (onText, onArt*). Parsing,
// decoding the cover and everything the screen uses happen in music::loop() on
// the main loop.
#pragma once
#include <Arduino.h>
#include "jpeg_decoder.h"   // esp_jpeg, part of the esp32 Arduino core
#include "music_ui.h"

namespace music {

enum class Source : uint8_t { None, Phone, Apple };
enum Button : uint8_t { BACK = 0, PLAY_PAUSE = 1, SKIP = 2 };

struct Track {
  int8_t state = -1;         // -1 nothing playing, 0 paused, 1 playing
  char title[96] = "";
  char artist[64] = "";
  uint32_t artKey = 0;       // which cover belongs to this song (0 = none)
};

Track now;                   // main loop only
Source source = Source::None;
uint16_t sourceHandle = 0xffff;   // phone connection the song came from
uint32_t changedMs = 0;      // last time the song or play state changed
uint32_t heardMs = 0;        // last time a phone told us anything about music

// Cover: decoded picture shown on the screen (PSRAM)
uint16_t* art = nullptr;
uint32_t artKeyShown = 0;

// ---- In from the Bluetooth task ---------------------------------------------
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
char textIn[400];
volatile bool textPending = false;
uint16_t textHandle = 0xffff;

constexpr uint32_t JPG_MAX = 96 * 1024;   // a 464 x 464 cover at quality 75 is ~25-50 KB
uint8_t* jpg = nullptr;      // cover as it arrives (PSRAM)
uint32_t jpgKey = 0, jpgLen = 0, jpgGot = 0;
volatile bool jpgReady = false;

void begin() {
  art = (uint16_t*)heap_caps_malloc(cat::COVER_N * cat::COVER_N * 2, MALLOC_CAP_SPIRAM);   // 430 KB
  jpg = (uint8_t*)heap_caps_malloc(JPG_MAX, MALLOC_CAP_SPIRAM);
  if (!art || !jpg) Serial.println("music: no PSRAM for covers");
}

// MUSIC write from a phone (already checked: this phone typed the PIN).
void onText(uint16_t handle, const uint8_t* d, size_t n) {
  portENTER_CRITICAL(&mux);
  n = min(n, sizeof textIn - 1);
  memcpy(textIn, d, n);
  textIn[n] = 0;
  textHandle = handle;
  textPending = true;
  portEXIT_CRITICAL(&mux);
}

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// ART write: 'B' key len (begin) | 'D' offset data... | 'E' key (end). Little endian.
void onArt(const uint8_t* d, size_t n) {
  if (!jpg || n < 5) return;
  portENTER_CRITICAL(&mux);
  if (d[0] == 'B' && n >= 9) {
    if (!jpgReady) {   // the last cover is still waiting to be decoded: drop this one
      jpgKey = rd32(d + 1);
      jpgLen = rd32(d + 5);
      jpgGot = 0;
      if (jpgLen > JPG_MAX) jpgLen = 0;
    }
  } else if (d[0] == 'D' && jpgLen && !jpgReady) {
    uint32_t off = rd32(d + 1);
    size_t len = n - 5;
    if (off == jpgGot && off + len <= jpgLen) {
      memcpy(jpg + off, d + 5, len);
      jpgGot += len;
    }
  } else if (d[0] == 'E' && jpgLen && !jpgReady) {
    if (rd32(d + 1) == jpgKey && jpgGot == jpgLen) jpgReady = true;
    else jpgLen = 0;
  }
  portEXIT_CRITICAL(&mux);
}

// ---- Text: UTF-8 to the letters Orbit's fonts have ----------------------------
// Accents are dropped (é -> e, ő -> o, ß -> s), curly quotes and dashes become
// plain ones; anything else (e.g. Japanese) is left out.
static const char FOLD[] =
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"
    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";

void foldText(const char* in, char* out, size_t outLen) {
  size_t o = 0;
  auto put = [&](const char* s) { while (*s && o + 1 < outLen) out[o++] = *s++; };
  const uint8_t* p = (const uint8_t*)in;
  while (*p && o + 1 < outLen) {
    uint32_t cp;
    int len;
    if (*p < 0x80) { cp = *p; len = 1; }
    else if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; len = 2; }
    else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; len = 3; }
    else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; len = 4; }
    else { p++; continue; }
    bool ok = true;
    for (int i = 1; i < len; i++) {
      if ((p[i] & 0xC0) != 0x80) { ok = false; len = i; break; }
      cp = cp << 6 | (p[i] & 0x3F);
    }
    p += len;
    if (!ok) continue;
    char one[2] = {0, 0};
    if (cp >= 32 && cp < 127) { one[0] = (char)cp; put(one); }
    else if (cp >= 0xC0 && cp < 0x180) { one[0] = FOLD[cp - 0xC0]; put(one); }
    else if (cp == 0x2018 || cp == 0x2019 || cp == 0xB4) put("'");
    else if (cp == 0x201C || cp == 0x201D) put("\"");
    else if (cp == 0x2013 || cp == 0x2014) put("-");
    else if (cp == 0x2026) put("...");
    else if (cp == 0xA0 || cp == 0x2009) put(" ");
  }
  out[o] = 0;
}

// ---- Main loop ----------------------------------------------------------------
enum Event : uint8_t { NOTHING = 0, NEW_SONG = 1, CHANGED = 2, STOPPED = 4 };

uint8_t pending = 0;   // events from set() since the last loop()

// iPhone: a new song without a cover. Ask the app for one once things settle
// (title and artist arrive one after the other).
bool needArt = false;
uint32_t needArtAtMs = 0;

// Called with a song from either source (main loop).
void set(Source src, uint16_t handle, int8_t state, const char* title, const char* artist,
         uint32_t artKey) {
  Track t;
  t.state = state;
  foldText(title, t.title, sizeof t.title);
  foldText(artist, t.artist, sizeof t.artist);
  t.artKey = artKey;
  if (state >= 0 && !t.title[0]) t.state = -1;   // no song name: treat as nothing playing
  const bool sameSong = !strcmp(t.title, now.title) && !strcmp(t.artist, now.artist);
  const bool newSong = t.state >= 0 && (!sameSong || now.state < 0);
  // iPhone: the cover comes separately from the app; keep it while the song stays
  if (src == Source::Apple) {
    t.artKey = sameSong ? now.artKey : 0;
    if (!sameSong && t.title[0]) { needArt = true; needArtAtMs = millis() + 800; }
  }
  const bool changed = newSong || t.state != now.state || t.artKey != now.artKey;
  heardMs = millis();
  source = src;
  sourceHandle = handle;
  if (t.state < 0 && now.state >= 0) pending |= STOPPED;
  if (newSong && t.state == 1) pending |= NEW_SONG;
  if (changed) { pending |= CHANGED; changedMs = millis(); }
  now = t;
}

// Phone text: one key=value per line: p=-1|0|1, t=title, a=artist, k=cover key
void parseText(uint16_t handle, char* s) {
  // "c=<key>\nf=<title>": the iPhone app found a cover for the song <title>
  if (s[0] == 'c' && s[1] == '=') {
    uint32_t key = strtoul(s + 2, nullptr, 10);
    char* f = strstr(s, "\nf=");
    if (f && !strcmp(f + 3, now.title)) { now.artKey = key; pending |= CHANGED; }
    return;
  }
  int8_t state = now.state;
  char title[200] = "", artist[120] = "";
  uint32_t key = 0;
  bool haveTitle = false, haveArtist = false;
  for (char* line = strtok(s, "\n"); line; line = strtok(nullptr, "\n")) {
    if (line[0] && line[1] == '=') {
      const char* v = line + 2;
      if (line[0] == 'p') state = (int8_t)constrain(atoi(v), -1, 1);
      if (line[0] == 't') { strlcpy(title, v, sizeof title); haveTitle = true; }
      if (line[0] == 'a') { strlcpy(artist, v, sizeof artist); haveArtist = true; }
      if (line[0] == 'k') key = strtoul(v, nullptr, 10);
    }
  }
  // Only the play state changed: keep the song
  if (!haveTitle) { set(Source::Phone, handle, state, now.title, now.artist, now.artKey); return; }
  set(Source::Phone, handle, state, title, haveArtist ? artist : "", key);
}

bool decodeArt() {
  esp_jpeg_image_cfg_t cfg = {};
  cfg.indata = jpg;
  cfg.indata_size = jpgLen;
  cfg.outbuf = (uint8_t*)art;
  cfg.outbuf_size = cat::COVER_N * cat::COVER_N * 2;
  cfg.out_format = JPEG_IMAGE_FORMAT_RGB565;
  cfg.out_scale = JPEG_IMAGE_SCALE_0;
  esp_jpeg_image_output_t info = {};
  if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK || info.width != cat::COVER_N ||
      info.height != cat::COVER_N) {
    Serial.printf("music: cover is %dx%d, want %d\n", info.width, info.height, cat::COVER_N);
    return false;
  }
  return esp_jpeg_decode(&cfg, &info) == ESP_OK;
}

// Every loop() pass. Returns the Event bits since the last call.
uint8_t loop() {
  if (textPending) {
    char buf[sizeof textIn];
    uint16_t h;
    portENTER_CRITICAL(&mux);
    memcpy(buf, textIn, sizeof buf);
    h = textHandle;
    textPending = false;
    portEXIT_CRITICAL(&mux);
    parseText(h, buf);
  }
  if (jpgReady) {
    uint32_t t0 = millis();
    bool ok = art && decodeArt();
    if (ok) { artKeyShown = jpgKey; pending |= CHANGED; }
    Serial.printf("music: cover %u bytes %s in %u ms\n", (unsigned)jpgLen, ok ? "ok" : "bad",
                  (unsigned)(millis() - t0));
    portENTER_CRITICAL(&mux);
    jpgReady = false;
    jpgLen = 0;
    portEXIT_CRITICAL(&mux);
  }
  uint8_t e = pending;
  pending = 0;
  return e;
}

// The text for "need=art" (ble.h sends it to the iPhone), or nullptr.
bool takeNeedArt(char* out, size_t n) {
  if (!needArt || (int32_t)(millis() - needArtAtMs) < 0 || source != Source::Apple) return false;
  needArt = false;
  if (!now.title[0]) return false;
  snprintf(out, n, "need=art\nt=%s\na=%s", now.title, now.artist);
  return true;
}

bool playing() { return now.state == 1; }
bool known() { return now.state >= 0; }
const uint16_t* cover() { return now.artKey && now.artKey == artKeyShown ? art : nullptr; }

// The phone this came from went away (its Bluetooth link closed).
void linkLost(uint16_t handle) {
  if (handle == sourceHandle) sourceHandle = 0xffff;
}
bool linked() { return sourceHandle != 0xffff; }

// Pressing a button looks right at once; the phone confirms a moment later.
void pressedLocally(Button b) {
  if (b == PLAY_PAUSE && now.state >= 0) { now.state = now.state == 1 ? 0 : 1; changedMs = millis(); }
}

}  // namespace music

// audio.h - purr + chirp through the speaker (ES8311) and "hearing" through the
// two microphones (ES7210), on the Waveshare ESP32-S3-Touch-AMOLED-1.75.
//
// Both chips share one I2S port: the ESP32 sends the speaker sound on GPIO8 and
// reads the microphones on GPIO10. The microphone chip runs in plain stereo
// I2S (MIC1 left, MIC2 right) so the same 16 kHz clocks serve both.
#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "ESP_I2S.h"
#include "es8311.h"

namespace audio {

// ---- Pins (Waveshare HARDWARE_REFERENCE.md, "I2S audio interface")
constexpr int PIN_MCLK = 42, PIN_BCLK = 9, PIN_WS = 45, PIN_DOUT = 8, PIN_DIN = 10;
constexpr int PIN_PA = 46;                 // speaker amplifier on/off
constexpr uint8_t ES7210_ADDR = 0x40;

// ---- Settings
// Is a speaker plugged into the board's speaker connector? Orbit has none for now:
// the speaker chip (ES8311) and its amplifier then stay powered down and no purr or
// chirp is played. The microphones work either way (the ESP32 makes the I2S clocks
// for both chips, the microphone chip doesn't need the speaker chip).
// Set to true and re-upload once a speaker is fitted.
constexpr bool HAS_SPEAKER = false;
constexpr uint32_t RATE = 16000;
constexpr int SPEAKER_VOLUME = 75;         // 0..100
constexpr float PURR_GAIN = 1.0f;          // purr loudness
constexpr float LOUD_FACTOR = 6.0f;        // a clap must be this many times the background noise
constexpr float LOUD_MIN = 1200.0f;        // ...and at least this loud (raw RMS)
constexpr bool PRINT_MIC = true;           // mic level on Serial every 2 s, to tune the two above

I2SClass i2s;
volatile bool enabled = true;
volatile bool purr = false;
volatile bool chirpReq = false;
volatile bool loud = false;
volatile float level = 0;
volatile uint32_t wokeMs = 0;   // microphones just powered up again: ignore their pop
bool ok = false;

static void es7210Write(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(ES7210_ADDR); Wire.write(reg); Wire.write(v); Wire.endTransmission();
}

// Register sequence from Espressif's es7210 driver (esp-bsp), set up for
// 16 kHz, MCLK = 256 x 16 kHz, 16-bit standard I2S, no TDM, 24 dB mic gain.
static bool es7210Init() {
  Wire.beginTransmission(ES7210_ADDR);
  if (Wire.endTransmission() != 0) return false;
  es7210Write(0x00, 0xFF); es7210Write(0x00, 0x32);           // reset
  es7210Write(0x09, 0x30); es7210Write(0x0A, 0x30);           // power-up timing
  es7210Write(0x23, 0x2A); es7210Write(0x22, 0x0A);           // high-pass filters
  es7210Write(0x21, 0x2A); es7210Write(0x20, 0x0A);
  es7210Write(0x11, 0x60);                                    // 16-bit, I2S format
  es7210Write(0x12, 0x00);                                    // TDM off
  es7210Write(0x40, 0xC3);                                    // analog power, VMID
  es7210Write(0x41, 0x70); es7210Write(0x42, 0x70);           // mic bias 2.87 V
  for (uint8_t r = 0x43; r <= 0x46; r++) es7210Write(r, 0x08 | 0x10);   // 24 dB gain
  for (uint8_t r = 0x47; r <= 0x4A; r++) es7210Write(r, 0x08);          // mic power
  es7210Write(0x07, 0x20);                                    // OSR
  es7210Write(0x02, 0xC1);                                    // adc_div 1, doubler, dll
  es7210Write(0x04, 0x01); es7210Write(0x05, 0x00);           // LRCK divider 256
  es7210Write(0x06, 0x04);                                    // DLL power down
  es7210Write(0x4B, 0x0F); es7210Write(0x4C, 0x0F);           // bias, ADC, PGA on
  es7210Write(0x00, 0x71); es7210Write(0x00, 0x41);           // start
  return true;
}

static es8311_handle_t spk = nullptr;
static bool es8311Init() {
  if (!spk) spk = es8311_create(0, ES8311_ADDRESS_0);   // once; init() below can run again
  es8311_handle_t h = spk;
  if (!h) return false;
  const es8311_clock_config_t clk = {
    .mclk_inverted = false,
    .sclk_inverted = false,
    .mclk_from_mclk_pin = true,
    .mclk_frequency = (int)(RATE * 256),
    .sample_frequency = (int)RATE,
  };
  if (es8311_init(h, &clk, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16) != ESP_OK) return false;
  es8311_sample_frequency_config(h, clk.mclk_frequency, clk.sample_frequency);
  es8311_voice_volume_set(h, SPEAKER_VOLUME, NULL);
  return true;
}

// ---- Sound synthesis ---------------------------------------------------------
struct Synth {
  uint32_t n = 0;            // sample counter
  float lp1 = 0, lp2 = 0, hp = 0;
  uint32_t rnd = 12345;
  float chirpT = -1;         // seconds into the chirp, <0 = none
  float purrAmp = 0;         // smooth fade in / out

  float noise() { rnd = rnd * 1664525u + 1013904223u; return ((int32_t)rnd >> 8) / 8388608.0f; }

  // Fills `frames` stereo frames, returns true if anything audible was made.
  bool fill(int16_t* out, int frames, bool wantPurr) {
    bool any = false;
    for (int i = 0; i < frames; i++, n++) {
      const float t = n / (float)RATE;
      purrAmp += ((wantPurr ? 1.f : 0.f) - purrAmp) * 0.0006f;
      float s = 0;
      if (purrAmp > 0.002f) {
        // Rumbly noise between ~100 and ~700 Hz, pulsed ~24 times a second,
        // in slow "breaths" (in, out, in, out...).
        float w = noise();
        lp1 += (w - lp1) * 0.24f; lp2 += (lp1 - lp2) * 0.24f; hp += (lp2 - hp) * 0.04f;
        float band = (lp2 - hp) * 3.2f;
        float pulse = 0.5f + 0.5f * sinf(6.2831853f * 24.f * t); pulse = pulse * pulse * pulse;
        float p = fmodf(t, 1.8f) / 1.8f;
        float breath = p < 0.5f ? sinf(3.14159f * p / 0.5f) : 0.75f * sinf(3.14159f * (p - 0.5f) / 0.5f);
        s += band * (0.25f + 0.75f * pulse) * (0.35f + 0.65f * breath) * purrAmp * PURR_GAIN;
      }
      if (chirpT >= 0) {
        // Little "mrrp": quick upward glide with a trill.
        const float L = 0.32f;
        float f = chirpT < 0.12f ? 520 + 2500 * chirpT : 820 - 300 * (chirpT - 0.12f);
        float env = sinf(3.14159f * chirpT / L);
        float trill = 0.6f + 0.4f * sinf(6.2831853f * 32 * chirpT);
        static float ph = 0;
        ph += 6.2831853f * f / RATE;
        if (ph > 6.2831853f) ph -= 6.2831853f;
        s += 0.32f * sinf(ph) * env * trill;
        chirpT += 1.0f / RATE;
        if (chirpT > L) chirpT = -1;
      }
      if (s > 1) s = 1;
      if (s < -1) s = -1;
      int16_t v = (int16_t)(s * 30000);
      out[2 * i] = v; out[2 * i + 1] = v;
      if (v > 200 || v < -200) any = true;
    }
    return any;
  }
};

static void task(void*) {
  constexpr int FR = 256;   // 16 ms per block
  static int16_t out[FR * 2], in[FR * 2];
  static Synth syn;
  float floorRms = -1;
  const uint32_t startMs = millis();
  uint32_t paOffAt = 0, deafUntil = 0, printAt = 0, refractory = 0;
  for (;;) {
    if (!enabled) { digitalWrite(PIN_PA, LOW); vTaskDelay(pdMS_TO_TICKS(100)); continue; }
    if (chirpReq) { chirpReq = false; if (HAS_SPEAKER) syn.chirpT = 0; }
    // No speaker: `out` stays silent (zeros), only the microphones are read.
    bool sound = HAS_SPEAKER &&
                 (syn.fill(out, FR, purr) || syn.chirpT >= 0 || syn.purrAmp > 0.01f);
    uint32_t now = millis();
    if (sound) { paOffAt = now + 400; deafUntil = now + 700; digitalWrite(PIN_PA, HIGH); }
    else if ((int32_t)(now - paOffAt) > 0) digitalWrite(PIN_PA, LOW);
    i2s.write((uint8_t*)out, sizeof out);

    size_t got = i2s.readBytes((char*)in, sizeof in);
    int ns = got / 2;
    if (ns > 0 && now - startMs > 800 && now - wokeMs > 800) {   // skip the microphones' power-on pop
      double acc = 0;
      for (int i = 0; i < ns; i++) acc += (double)in[i] * in[i];
      float rms = sqrtf(acc / ns);
      level = rms;
      if (floorRms < 0) floorRms = rms;
      bool listening = (int32_t)(now - deafUntil) > 0;   // not while we make sound ourselves
      if (listening && (int32_t)(now - refractory) > 0 &&
          rms > floorRms * LOUD_FACTOR && rms > LOUD_MIN) {
        loud = true;
        refractory = now + 1200;
      }
      if (rms < floorRms * 3 || floorRms < 1) floorRms += (rms - floorRms) * 0.01f;
      if (PRINT_MIC && (int32_t)(now - printAt) > 0) {
        printAt = now + 2000;
        Serial.printf("mic rms %.0f (background %.0f, a clap needs > %.0f)\n", rms, floorRms,
                      fmaxf(floorRms * LOUD_FACTOR, LOUD_MIN));
      }
    }
  }
}

static void es8311Write(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(0x18); Wire.write(reg); Wire.write(v); Wire.endTransmission();
}
// Speaker chip into its lowest-power state (Espressif esp_codec_dev es8311_suspend).
static void es8311Off() {
  const uint8_t sp[][2] = {{0x32, 0x00}, {0x17, 0x00}, {0x0E, 0xFF}, {0x12, 0x02}, {0x14, 0x00},
                           {0x0D, 0xFA}, {0x15, 0x00}, {0x02, 0x10}, {0x00, 0x00}, {0x00, 0x1F},
                           {0x01, 0x30}, {0x01, 0x00}, {0x45, 0x00}, {0x0D, 0xFC}, {0x02, 0x00}};
  for (auto& r : sp) es8311Write(r[0], r[1]);
}

// Call after Wire.begin(). Returns false if the audio chips didn't answer;
// the cat then just stays silent and deaf.
bool begin() {
  pinMode(PIN_PA, OUTPUT);
  digitalWrite(PIN_PA, LOW);
  i2s.setPins(PIN_BCLK, PIN_WS, PIN_DOUT, PIN_DIN, PIN_MCLK);
  i2s.setTimeout(100);
  if (!i2s.begin(I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) {
    Serial.println("audio: I2S did not start");
    return false;
  }
  bool spkOk = false;
  if (HAS_SPEAKER) spkOk = es8311Init();
  else es8311Off();
  bool mic = es7210Init();
  Serial.printf("audio: speaker %s, microphone chip %s\n",
                !HAS_SPEAKER ? "off (HAS_SPEAKER = false)" : spkOk ? "ok" : "MISSING",
                mic ? "ok" : "MISSING");
  ok = spkOk || mic;
  if (ok) xTaskCreatePinnedToCore(task, "audio", 4096, nullptr, 2, nullptr, 0);
  return ok;
}

// ---- Power: while Orbit's screen is off, both audio chips are put to sleep (no
// microphone bias, no speaker output stage). Sequences from Espressif's
// esp_codec_dev drivers (es7210_stop, es8311_suspend). wake() sets them up again.
bool asleep = false;

void sleep() {
  enabled = false;
  purr = false;
  digitalWrite(PIN_PA, LOW);
  if (!ok || asleep) return;
  asleep = true;
  const uint8_t mic[][2] = {{0x47, 0xFF}, {0x48, 0xFF}, {0x49, 0xFF}, {0x4A, 0xFF}, {0x4B, 0xFF},
                            {0x4C, 0xFF}, {0x40, 0xC0}, {0x01, 0x7F}, {0x06, 0x07}};
  for (auto& r : mic) es7210Write(r[0], r[1]);
  if (HAS_SPEAKER) es8311Off();   // without a speaker it is already off
}

void wake() {
  if (ok && asleep) {
    if (HAS_SPEAKER) es8311Init();
    es7210Init();
    asleep = false;
    wokeMs = millis();
  }
  enabled = true;
}

void chirp() { if (HAS_SPEAKER) chirpReq = true; }
bool takeLoud() { bool l = loud; loud = false; return l; }

}  // namespace audio

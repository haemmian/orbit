// board.h - battery (AXP2101 power chip) and clock (PCF85063 real-time clock)
// on the Waveshare ESP32-S3-Touch-AMOLED-1.75. Both sit on the shared I2C bus.
#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "ui.h"

namespace board {

// ---- I2C helpers
static int read8(uint8_t addr, uint8_t reg) {
  Wire.beginTransmission(addr); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom((int)addr, 1) != 1) return -1;
  return Wire.read();
}
static bool write8(uint8_t addr, uint8_t reg, uint8_t v) {
  Wire.beginTransmission(addr); Wire.write(reg); Wire.write(v);
  return Wire.endTransmission() == 0;
}
static void setBits(uint8_t addr, uint8_t reg, uint8_t mask) {
  int v = read8(addr, reg);
  if (v >= 0) write8(addr, reg, (uint8_t)v | mask);
}

// ---- Battery (AXP2101 at 0x34; registers as in Lewis He's XPowersLib)
constexpr uint8_t AXP = 0x34;
bool pmuOk = false;

void batteryBegin() {
  pmuOk = read8(AXP, 0x00) >= 0;
  if (!pmuOk) return;
  setBits(AXP, 0x68, 0x01);   // battery detection on
  setBits(AXP, 0x30, 0x01);   // battery voltage measurement on
  setBits(AXP, 0x18, 0x08);   // fuel gauge on (gives the % value)
}

cat::BatteryInfo readBattery() {
  cat::BatteryInfo b;
  if (!pmuOk) return b;
  int s1 = read8(AXP, 0x00), s2 = read8(AXP, 0x01);
  if (s1 < 0 || s2 < 0) return b;
  b.usb = (s1 & 0x20) && !(s2 & 0x08);         // VBUS good, not "VBUS absent"
  b.charging = ((s2 >> 5) & 0x03) == 0x01;
  if (s1 & 0x08) {                             // battery connected
    int pct = read8(AXP, 0xA4);
    b.percent = pct < 0 ? -1 : pct > 100 ? 100 : pct;
    int h = read8(AXP, 0x34), l = read8(AXP, 0x35);
    if (h >= 0 && l >= 0) b.millivolts = ((h & 0x1F) << 8) | l;
  }
  return b;
}

// ---- Clock (PCF85063 at 0x51)
constexpr uint8_t RTC = 0x51;
static uint8_t bcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }
static int unbcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }

struct Time { bool valid; int year, month, day, weekday, hour, minute, second; };

Time readTime() {
  Time t{};
  Wire.beginTransmission(RTC); Wire.write(0x04);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom((int)RTC, 7) != 7) return t;
  uint8_t r[7];
  for (int i = 0; i < 7; i++) r[i] = Wire.read();
  t.valid = !(r[0] & 0x80);                    // "oscillator stopped" flag clear = time is good
  t.second = unbcd(r[0] & 0x7F); t.minute = unbcd(r[1] & 0x7F); t.hour = unbcd(r[2] & 0x3F);
  t.day = unbcd(r[3] & 0x3F); t.weekday = r[4] & 7; t.month = unbcd(r[5] & 0x1F);
  t.year = 2000 + unbcd(r[6]);
  if (t.year < 2024) t.valid = false;
  return t;
}

// Local time from a Unix time + the phone's offset to UTC in minutes.
void setTime(int64_t unixSeconds, int offsetMinutes) {
  int64_t s = unixSeconds + (int64_t)offsetMinutes * 60;
  int64_t days = s / 86400;
  int rem = (int)(s % 86400);
  int weekday = (int)((days + 4) % 7);   // 1970-01-01 was a Thursday
  // civil-from-days (Howard Hinnant)
  days += 719468;
  int64_t era = days / 146097;
  int doe = (int)(days - era * 146097);
  int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int y = (int)(yoe + era * 400), doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
  if (m <= 2) y++;
  write8(RTC, 0x00, 0x00);                     // 24 h mode, clock running
  Wire.beginTransmission(RTC);
  Wire.write(0x04);
  Wire.write(bcd(rem % 60)); Wire.write(bcd((rem / 60) % 60)); Wire.write(bcd(rem / 3600));
  Wire.write(bcd(d)); Wire.write((uint8_t)weekday); Wire.write(bcd(m)); Wire.write(bcd(y % 100));
  Wire.endTransmission();
}

}  // namespace board

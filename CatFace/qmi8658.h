// qmi8658.h - minimal accelerometer reader for the QMI8658 on the Waveshare
// ESP32-S3-Touch-AMOLED-1.75 (shared I2C bus with the touch chip and RTC).
// Same file as in WaterPuck.
#pragma once
#include <Arduino.h>
#include <Wire.h>

class Qmi8658 {
 public:
  uint8_t addr = 0;

  bool begin() {   // call after Wire.begin(...)
    static const uint8_t addrs[] = {0x6B, 0x6A};
    for (uint8_t a : addrs) {
      if (read8(a, 0x00) == 0x05) { addr = a; break; }   // WHO_AM_I
    }
    if (!addr) return false;
    write8(0x60, 0xB0);  delay(20);   // RESET register: soft reset
    write8(0x02, 0x40);               // CTRL1: register address auto-increment, little endian
    write8(0x03, 0x05);               // CTRL2: accelerometer +-2 g, 250 Hz
    write8(0x06, 0x01);               // CTRL5: accelerometer low-pass filter on
    write8(0x08, 0x01);               // CTRL7: accelerometer on, gyro off
    delay(30);
    return true;
  }

  // Acceleration in g along the chip's x, y, z axes. At rest it reads +1 g on
  // the axis pointing UP (away from the ground).
  bool read(float& ax, float& ay, float& az) {
    uint8_t b[6];
    if (!readN(0x35, b, 6)) return false;   // AX_L .. AZ_H
    ax = (int16_t)(b[0] | b[1] << 8) / 16384.0f;
    ay = (int16_t)(b[2] | b[3] << 8) / 16384.0f;
    az = (int16_t)(b[4] | b[5] << 8) / 16384.0f;
    return true;
  }

  // Accelerometer-only, very low rate: for idle sleep.
  void lowPower(bool on) { write8(0x03, on ? 0x0D : 0x05); }

 private:
  void write8(uint8_t reg, uint8_t v) {
    Wire.beginTransmission(addr); Wire.write(reg); Wire.write(v); Wire.endTransmission();
  }
  static uint8_t read8(uint8_t a, uint8_t reg) {
    Wire.beginTransmission(a); Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return 0xFF;
    if (Wire.requestFrom((int)a, 1) != 1) return 0xFF;
    return Wire.read();
  }
  bool readN(uint8_t reg, uint8_t* buf, uint8_t n) {
    Wire.beginTransmission(addr); Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)addr, (int)n) != n) return false;
    for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
    return true;
  }
};

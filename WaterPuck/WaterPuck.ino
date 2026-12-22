// WaterPuck - a round screen half full of water that stays level as you turn it.
// Board: Waveshare ESP32-S3-Touch-AMOLED-1.75 (466x466 CO5300 AMOLED, QMI8658 motion sensor).
//
// Arduino IDE setup
//   Boards Manager: "esp32 by Espressif Systems" 3.1.0 or newer.
//   Board: "Waveshare ESP32-S3-Touch-AMOLED-1.75" if your esp32 package lists it,
//          otherwise "ESP32S3 Dev Module" with PSRAM: OPI PSRAM (ESP32-S3R8), Flash Size: 16MB,
//          USB CDC On Boot: Enabled.
//   Library Manager: "GFX Library for Arduino" by Moon On Our Nation (1.6.x).
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include "qmi8658.h"
#include "water.h"

// ---- Board pins (Waveshare 1.75: examples/arduino/libraries/Mylibrary/pin_config.h)
constexpr int PIN_QSPI_CS = 12, PIN_QSPI_CLK = 38;
constexpr int PIN_QSPI_D0 = 4, PIN_QSPI_D1 = 5, PIN_QSPI_D2 = 6, PIN_QSPI_D3 = 7;
constexpr int PIN_AMOLED_RST = 39;          // the 1.75 has no separate panel-enable GPIO
constexpr int PIN_I2C_SDA = 15, PIN_I2C_SCL = 14;

// ---- Settings ---------------------------------------------------------------
constexpr int     SCREEN      = 466;
constexpr uint8_t BRIGHTNESS  = 200;   // 0..255
constexpr uint8_t DIM_LEVEL   = 40;    // brightness after lying still for a while
constexpr uint32_t DIM_AFTER_S = 45;   // AMOLED pixels age when they show the same
constexpr uint32_t OFF_AFTER_S = 180;  // picture for hours, so dim, then switch off
constexpr float   WAKE_G      = 0.06f; // how much movement wakes it up

// How the motion sensor sits relative to the screen. Screen x points to the
// right edge, screen y to the bottom edge, as you look at the display.
// Pick which sensor axis (0 = x, 1 = y, 2 = z) lines up with each, and its sign.
// Set CALIBRATE = true, hold the puck upright and watch the Serial Monitor.
constexpr int  SCREEN_X_AXIS = 1, SCREEN_X_SIGN = +1;  // 1.75: set from tilt-test photos
constexpr int  SCREEN_Y_AXIS = 0, SCREEN_Y_SIGN = -1;
constexpr bool CALIBRATE     = false;

Arduino_DataBus* bus = new Arduino_ESP32QSPI(PIN_QSPI_CS, PIN_QSPI_CLK,
    PIN_QSPI_D0, PIN_QSPI_D1, PIN_QSPI_D2, PIN_QSPI_D3);
// Offsets (6, 0, 0, 0) as in Waveshare's 1.75 examples.
Arduino_CO5300* gfx = new Arduino_CO5300(bus, PIN_AMOLED_RST, 0 /* rotation */,
    SCREEN, SCREEN, 6, 0, 0, 0);

Qmi8658 imu;
water::Sim<SCREEN> sim;

constexpr int STRIP = 34;                  // rows per push; must be even for this panel
static uint16_t strip[SCREEN * STRIP];     // ~31 KB in fast internal RAM

float gx = 0, gy = 1, lastGx = 0, lastGy = 1;
uint32_t lastUs = 0, lastMoveMs = 0;
enum { AWAKE, DIMMED, OFF } power = AWAKE;

void setBrightness(uint8_t b) { gfx->setBrightness(b); }

void drawFrame() {
  sim.prepare();
  for (int y = 0; y < SCREEN; y += STRIP) {
    int rows = min(STRIP, SCREEN - y);
    sim.render(strip, y, rows);
    gfx->draw16bitRGBBitmap(0, y, strip, SCREEN, rows);
  }
}

void setup() {
  Serial.begin(115200);

  if (!gfx->begin(80000000)) Serial.println("Display did not start. Check board selection.");
  gfx->fillScreen(0x0000);
  setBrightness(BRIGHTNESS);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  if (imu.begin()) Serial.printf("QMI8658 found at 0x%02X\n", imu.addr);
  else Serial.println("QMI8658 not found on I2C SDA15/SCL14.");

  sim.begin();
  lastUs = micros();
  lastMoveMs = millis();
}

void loop() {
  uint32_t now = micros();
  float dt = (now - lastUs) * 1e-6f;
  lastUs = now;

  float a[3];
  if (imu.read(a[0], a[1], a[2])) {
    // The sensor reads +1 g pointing up; gravity pulls the other way.
    float sx = -SCREEN_X_SIGN * a[SCREEN_X_AXIS];
    float sy = -SCREEN_Y_SIGN * a[SCREEN_Y_AXIS];
    const float k = 0.35f;  // light smoothing of sensor noise
    gx += (sx - gx) * k;
    gy += (sy - gy) * k;

    if (CALIBRATE) {
      static uint32_t lastPrint = 0;
      if (millis() - lastPrint > 300) {
        lastPrint = millis();
        Serial.printf("raw x=%+.2f y=%+.2f z=%+.2f | screen gx=%+.2f gy=%+.2f "
                      "(held upright you want gx~0, gy~+1)\n", a[0], a[1], a[2], gx, gy);
      }
    }
  }

  // Idle handling: AMOLED pixels age if the same picture stays on for hours.
  if (fabsf(gx - lastGx) + fabsf(gy - lastGy) > WAKE_G) {
    lastGx = gx; lastGy = gy;
    lastMoveMs = millis();
    if (power != AWAKE) {
      if (power == OFF) imu.lowPower(false);
      power = AWAKE;
      setBrightness(BRIGHTNESS);
    }
  }
  uint32_t still = (millis() - lastMoveMs) / 1000;
  if (power == AWAKE && still > DIM_AFTER_S) { power = DIMMED; setBrightness(DIM_LEVEL); }
  if (power == DIMMED && still > OFF_AFTER_S) {
    power = OFF;
    setBrightness(0);
    gfx->fillScreen(0x0000);
    imu.lowPower(true);
  }
  if (power == OFF) { delay(100); return; }   // check for movement 10x a second

  sim.update(gx, gy, dt);
  drawFrame();

  static uint32_t frames = 0, fpsT = 0;
  frames++;
  if (millis() - fpsT > 5000) {
    if (!CALIBRATE) Serial.printf("%.1f fps\n", frames * 1000.0f / (millis() - fpsT));
    frames = 0; fpsT = millis();
  }
}

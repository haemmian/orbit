// HelloOrbit - bring-up test for the Waveshare ESP32-S3-Touch-AMOLED-1.75.
// Shows colour bars + text on the AMOLED and scans the I2C bus over Serial.
// Pins from Waveshare's examples/arduino/libraries/Mylibrary/pin_config.h.
#include <Arduino_GFX_Library.h>
#include <Wire.h>

constexpr int LCD_CS = 12, LCD_SCLK = 38, LCD_D0 = 4, LCD_D1 = 5, LCD_D2 = 6, LCD_D3 = 7;
constexpr int LCD_RESET = 39, I2C_SDA = 15, I2C_SCL = 14;

Arduino_DataBus* bus = new Arduino_ESP32QSPI(LCD_CS, LCD_SCLK, LCD_D0, LCD_D1, LCD_D2, LCD_D3);
Arduino_CO5300* gfx = new Arduino_CO5300(bus, LCD_RESET, 0, 466, 466, 6, 0, 0, 0);

void scanI2C() {
  Serial.println("I2C scan:");
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) Serial.printf("  found 0x%02X\n", a);
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("HelloOrbit starting");
  Wire.begin(I2C_SDA, I2C_SCL);
  if (!gfx->begin()) Serial.println("gfx->begin() failed");
  gfx->fillScreen(RGB565_BLACK);
  gfx->setBrightness(160);
  const uint16_t bars[] = {RGB565_RED, RGB565_GREEN, RGB565_BLUE, RGB565_WHITE, RGB565_CYAN, RGB565_MAGENTA};
  for (int i = 0; i < 6; i++) gfx->fillRect(0, 100 + i * 45, 466, 45, bars[i]);
  gfx->drawCircle(233, 233, 232, RGB565_YELLOW);   // should touch the round edge
  gfx->setTextColor(RGB565_WHITE);
  gfx->setTextSize(4);
  gfx->setCursor(120, 40);
  gfx->println("ORBIT");
  scanI2C();
}

void loop() {
  static uint32_t n = 0;
  Serial.printf("alive %lu\n", (unsigned long)n++);
  delay(1000);
}

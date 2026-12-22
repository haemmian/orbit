# Orbit

Arduino sketches for Orbit, a Waveshare ESP32-S3-Touch-AMOLED-1.75 (466x466 round AMOLED, QMI8658 motion sensor, ES8311/ES7210 audio).

| Sketch | What it does |
| --- | --- |
| `CatFace/` | Current firmware. The screen is a cat's face: eyes follow gravity, it blinks, gets dizzy when shaken, purrs when you stroke the screen, falls asleep when left alone and reacts to loud sounds. `tools/preview_cat.cpp` renders a preview on a PC. |
| `WaterPuck/` | A round screen half full of water that stays level as you turn it. |
| `HelloOrbit/` | Bring-up test: colour bars, text, and an I2C bus scan over Serial. |

![CatFace preview](cat_preview.png)

## Setup

- Arduino IDE, Boards Manager: "esp32 by Espressif Systems" 3.3.13.
- Board: "ESP32S3 Dev Module", PSRAM: OPI PSRAM, Flash Size: 16MB, USB CDC On Boot: Enabled.
- Libraries: "GFX Library for Arduino" 1.6.x; CatFace also needs "SensorLib" by Lewis He 0.3.x.

Each sketch's header comment has the details.

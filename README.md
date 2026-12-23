# Orbit

Arduino sketches for Orbit, a Waveshare ESP32-S3-Touch-AMOLED-1.75 (466x466 round AMOLED, QMI8658 motion sensor, ES8311/ES7210 audio).

| Sketch | What it does |
| --- | --- |
| `CatFace/` | Current firmware. The screen is a cat's face: eyes follow gravity, it blinks, gets dizzy when shaken, shows hearts when you stroke the screen (and purrs, once a speaker is fitted: `HAS_SPEAKER` in `CatFace/audio.h`), falls asleep when left alone, reacts to loud sounds and looks tired when the battery is low. Swipe down for battery and settings on one page, left for the watch, right for the song playing on the phone, up for the photo; each page slides in. The phone app (Bluetooth, PIN shown on Orbit) shows the battery, changes the settings and sets the clock. `tools/preview_cat.cpp` renders every screen on a PC. |
| `WaterPuck/` | A round screen half full of water that stays level as you turn it. |
| `HelloOrbit/` | Bring-up test: colour bars, text, and an I2C bus scan over Serial. |

![CatFace preview](cat_preview.png)

![Menu, settings, battery and watch](screens_preview.png)

## Setup

- Arduino IDE, Boards Manager: "esp32 by Espressif Systems" 3.3.13.
- Board: "ESP32S3 Dev Module", PSRAM: OPI PSRAM, Flash Size: 16MB, USB CDC On Boot: Enabled, Partition Scheme: "16M Flash (3MB APP/9.9MB FATFS)" (CatFace no longer fits the default 1.2 MB app space).
- Libraries: "GFX Library for Arduino" 1.6.x; CatFace also needs "SensorLib" by Lewis He 0.3.x and "NimBLE-Arduino" 2.x (Bluetooth for the phone app).

Each sketch's header comment has the details.

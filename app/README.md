# Orbit phone app

Flutter app (Android first, iPhone from the same code) that talks to Orbit
over Bluetooth Low Energy. It does what Orbit's Wi-Fi website did: battery,
brightness, screen-off timer, hearing, and setting Orbit's clock from the
phone, behind the same PIN.

The Bluetooth messages are described in [../protocol/BLE.md](../protocol/BLE.md);
the matching firmware side is [../protocol/ble.h](../protocol/ble.h).

## Get the Android app

1. On GitHub, open **Actions > Orbit app**, pick the newest green run.
2. Download **orbit-android-apk** (a zip with `orbit.apk`) at the bottom.
3. Copy `orbit.apk` to the phone and open it. Android asks once to allow
   installing apps from this source.

No Play Store account needed (that would cost USD 25 once).

## iPhone

The same code builds for iOS. Apple only lets signed apps on an iPhone:

* **Free:** run the workflow by hand with `ios: true`, download the unsigned
  `.ipa`, and install it with a free Apple ID using Sideloadly (Windows).
  The app then works for 7 days before it has to be re-installed.
* **Paid:** Apple Developer Program, USD 99 per year, for TestFlight or the
  App Store.

## Build it yourself

Needs Flutter 3.50 and the Android SDK (Android Studio installs it).

```
cd app
flutter pub get
flutter run          # phone plugged in with USB debugging on
flutter build apk    # build/app/outputs/flutter-apk/app-release.apk
```

## Code

* `lib/protocol.dart` - UUIDs, the STATUS message, the commands
* `lib/orbit_link.dart` - scanning, connecting, PIN, auto-reconnect when Orbit wakes up
* `lib/main.dart` - the screens
* `lib/style.dart` - the red/black/white look

Font: Anton by Vernon Adams, SIL Open Font License 1.1.

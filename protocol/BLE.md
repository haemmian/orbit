# Orbit Bluetooth protocol (v1)

How the Orbit phone app (`app/`) talks to Orbit over Bluetooth Low Energy.
The firmware side is [../CatFace/ble.h](../CatFace/ble.h).
It replaced Orbit's old Wi-Fi website (since removed): Orbit no longer has to run a Wi-Fi network and
web server, it only advertises over BLE and answers small messages.

The ESP32-S3 has BLE 5 only (no classic Bluetooth), which is all this needs.

## Advertising

| What | Value |
|---|---|
| Name (scan response) | `Orbit-Cat` |
| Service UUID (in the advertising packet) | `4f520001-3508-4858-912b-5322d6695a8f` |
| Interval | 500-1000 ms while awake (saves power, connects in about a second) |

Advertise only while Orbit is awake. When the screen goes off, stop
advertising and drop the connection; touching or picking Orbit up wakes it
and starts advertising again. The app keeps trying to reconnect, so it comes
back on its own.

## Characteristics

All values are UTF-8 text.

| Name | UUID | Properties |
|---|---|---|
| STATUS | `4f520002-3508-4858-912b-5322d6695a8f` | read, notify |
| COMMAND | `4f520003-3508-4858-912b-5322d6695a8f` | write (with response) |
| OTA | `4f520004-3508-4858-912b-5322d6695a8f` | write without response (firmware bytes) |
| MUSIC | `4f520006-3508-4858-912b-5322d6695a8f` | write, notify |
| ART | `4f520007-3508-4858-912b-5322d6695a8f` | write, write without response |
| PHOTO | `4f520008-3508-4858-912b-5322d6695a8f` | write, write without response (firmware 1.4+) |

### STATUS (Orbit -> phone)

A JSON object. Before the PIN is accepted on this connection it holds only:

```json
{"v":1,"auth":0}
{"v":1,"auth":0,"err":"pin"}     // last PIN was wrong
{"v":1,"auth":0,"err":"wait"}    // 5 wrong PINs: locked for 30 s
```

After the PIN, it is the JSON from `appStatusJson()` in CatFace.ino, plus
`v` and `auth`:

```json
{"v":1,"auth":1,"percent":82,"charging":0,"usb":0,"mv":3984,
 "brightness":3,"sleep":2,"hearing":1,"time":"14:05, 23.12.2026","mood":0,"fullin":-1}
```

| Key | Meaning |
|---|---|
| `percent` | battery 0-100, -1 if unknown |
| `charging`, `usb` | 0 / 1 |
| `mv` | battery millivolts |
| `brightness` | 0-4 (index into BRIGHTNESS_LEVELS) |
| `sleep` | 0-5: 1, 2, 5, 10, 30 min, never |
| `hearing` | 0 / 1, react to claps and loud sounds |
| `time` | Orbit's clock as text, `""` if not set |
| `fullin` | minutes until 100 % while charging, -1 if not known or not charging |
| `mood` | cat mood number (Normal, Sleepy, Asleep, Happy, Annoyed, Startled, Pet, Dizzy, Tired) |

Orbit notifies STATUS right after every COMMAND, and every 5 s while an
authorised phone is subscribed. The longest message is about 205 bytes. If a
phone's MTU is too small for a whole notification, the app reads STATUS
instead (a read is never cut).

### COMMAND (phone -> Orbit)

One `key=value` per write:

| Write | Effect |
|---|---|
| `pin=1020` | unlock this connection (5 wrong tries: 30 s lock) |
| `pin=1020,q` | the same, but quietly (no happy chirp): the app's music link in the background uses this |
| `brightness=0..4` | screen brightness |
| `sleep=0..5` | screen-off timer |
| `hearing=0/1` | react to sounds |
| `time=<unix seconds>,<UTC offset in minutes>` | set Orbit's clock, e.g. `time=1798034700,60` |
| `wake=1` | wake the cat up if it is sleepy or asleep (screen still on); it wakes up happy |
| `spin=0..4` | how the photo moves: still, slow (60 s a turn), medium (20 s), fast (8 s), stay upright (follows gravity); saved |
| `photo=0` | remove the photo from Orbit |
| `bye` | the phone is done; Orbit may disconnect |

Everything but `pin` is ignored until the PIN was accepted on this
connection. The PIN is APP_PIN in CatFace.ino.

When a phone stays connected for 1.5 s without the right PIN, Orbit shows the
PIN big on its own screen ("Type this code in the app"), with a hint if the last
try was wrong. An app that saved the PIN sends it at once, so this screen never
appears then. Once unlocked, the cat looks happy and chirps; the app then sets
Orbit's clock by itself.

### Firmware version (in STATUS)

Every authorised STATUS also has `fw` (e.g. `"1.6.0"`, shown to people) and `fwb` (internal build number, compared for updates,
from `CatFace/version.h`). No `fwb` means an Orbit from before wireless
updates; it needs one USB flash first. `"trial":1` means a just-installed
version is still checking itself (see below).

## Firmware update (over the air)

Orbit has two 3 MB app slots (partition scheme `app3M_fat9M_16MB`). An update
is written into the slot that is not running; Orbit switches only after the
whole file arrived and checks out. Code: `CatFace/ota.h`.

1. The app sends `ota=begin,<size>,<md5 hex>` on COMMAND. Orbit answers with
   STATUS `"ota":1,"got":0`, or `"ota":-1,"otaerr":"<why>"`. Refused when the
   battery is below 30 % and Orbit is not plugged in (`battery`), the size does
   not fit (`size`), an update runs already (`busy`) or the last one is still on
   trial (`trial`).
2. The app writes the file to OTA in chunks of (MTU - 3) bytes, 16384 bytes
   (one *window*) at a time, the last window shorter. After each window Orbit
   writes it to flash and notifies a short STATUS
   `{"v":1,"auth":1,"fw":..,"fwb":..,"ota":1,"got":<bytes so far>}`. The app
   sends the next window only after `got` reached the end of the last one.
3. After the last window the app sends `ota=end`. Orbit checks the MD5 and the
   image and answers `"ota":2` (restarting in 2.5 s) or `"ota":-1`
   (`check`).
4. `ota=cancel` stops an update. Other errors: `lost` (the phone that started
   it disconnected), `timeout` (no data for 20 s), `data` (more bytes than
   expected), `flash`.

While an update runs Orbit shows its progress, never sleeps, and keeps
Bluetooth on. A failed or interrupted update leaves the old version running.

After the restart the new version is on trial (ESP-IDF app rollback): it
confirms itself after running fine for 20 s (display and Bluetooth up). If it
crashes or restarts before that, or has not confirmed after 2 minutes, Orbit
goes back to the previous version by itself. The app compares `fwb` after
reconnecting to tell the person whether the update stuck.

The app only sends files that contain the text `ORBITFW|CatFace|<build>|<version>|`
(from `version.h`), so no other sketch can be sent by mistake. The GitHub
Actions build bundles the current CatFace firmware into the app.

## Music

Orbit shows what the phone plays (YouTube Music or any other player): cover,
song, artist and back / play-pause / skip buttons. A new song comes up on
its own screen for a while (COMMAND `musicshow=0..3`: 30 s, 1 min (default),
2 min, 5 min; STATUS `musicshow`), then the screen goes dark.
The back / play / skip buttons fade out 5 s after the song came up or the
last tap; a tap brings them back without pressing one. The cover can move
like the photo (COMMAND `mspin=0..4`, same values as `spin`, default 0 =
still; STATUS `mspin`); the title and buttons stay in place.
Touching or picking Orbit up shows the song again while the phone reconnects.
Swipe right from the cat to open it by hand, left to go back.

Bluetooth is off while the screen is dark (battery), so Orbit only hears
about new songs while it is awake. On waking up it advertises fast for 20 s
so a waiting phone is back within a second or two.

### Android: MUSIC and ART (phone -> Orbit)

The app's music link (a notification listener, it runs without the app being
open) reads the music notification and writes, after `pin=...,q`:

**MUSIC** write: UTF-8, one `key=value` per line, at most ~400 bytes.

| Key | Meaning |
|---|---|
| `p` | -1 nothing playing, 0 paused, 1 playing |
| `t` | song title |
| `a` | artist |
| `k` | cover key (any 32-bit number that changes with the cover), 0 = no cover |

A write with only `p=` changes the play state and keeps the song.
Orbit drops accents (é -> e) and leaves out letters its font doesn't have.

**ART** writes: the cover as a baseline JPEG of exactly 464 x 464 pixels,
at most 96 KB (about 25-50 KB at quality 75), in pieces. Numbers are
little endian. It fills the whole round screen; the title and buttons sit
see-through on a dark fade over its lower part. Every 16th `D` piece is a
write with response, so the phone never runs ahead.

| First byte | Then | |
|---|---|---|
| `B` | key (u32), length (u32) | begin |
| `D` | offset (u32), bytes | a piece, in order |
| `E` | key (u32) | end: Orbit decodes and shows it if `k` matches |

**MUSIC** notify (Orbit -> phone): a button on Orbit, `btn=prev`,
`btn=toggle` or `btn=next`.

### iPhone: Apple Media Service

iPhones don't let apps see what another app plays, so Orbit asks the iPhone
itself (CatFace/ams.h). After a phone typed the PIN, Orbit looks for Apple's
media service on that phone. On an iPhone it asks to pair once ("Pair with
Orbit-Cat?"), then gets the title, artist and play state, and sends the
buttons as AMS remote commands. AMS has no cover, so for each new song
Orbit notifies MUSIC `need=art\nt=<title>\na=<artist>` to the iPhone app.
The app looks the cover up with Apple's iTunes Search API (only title and
artist go out), sends it to ART as above, then writes MUSIC
`c=<key>\nf=<title>`; Orbit takes it if `<title>` is still the song playing.
When nothing is found the app writes `c=0\nf=<title>` and Orbit keeps the
note picture. Orbit asks up to 4 times per song, 15 s apart, while no cover
came (the app may have been asleep). After each cover Orbit notifies MUSIC
`art=ok` or `art=bad` (pieces missing); on `art=bad` the app sends it again
with every piece confirmed. The iPhone app has the `bluetooth-central`
background mode, so it wakes up for `need=art` while the music app is in front.
Because Orbit drops the link whenever its screen goes dark, the iPhone app
leaves a standing connect request with iOS (`connect(autoConnect: true)`, no
timeout): iOS reconnects when Orbit wakes and wakes the app for it, and the app
asks iOS for extra background time (`orbit/background` channel) while it looks
a cover up and sends it. This works while the app is open or in the background,
not after it was swiped away (iOS then never wakes it on purpose).
If pairing gets stuck after reflashing Orbit, forget Orbit-Cat in the
iPhone's Bluetooth settings and connect again.

## Photo

The app lets the person pick a picture, move and zoom it under a round
window, and sends the part inside as a baseline JPEG of exactly 464 x 464
pixels (29 whole 16-pixel blocks), at most 160 KB (40-90 KB at quality 88),
to **PHOTO**, with the same `B` / `D` / `E` pieces as ART (key, length,
offset, little endian). The app sends pieces without response and every 16th
with response, so it never runs ahead; if a piece went missing it sends the
whole photo once more, every piece with response.

Orbit decodes it, shows it at once on the photo screen (round, with a thin
red rim, stretched 466/464) and keeps the JPEG in its flash (FFat,
`/photo.jpg`), so it is still there after a restart. Swipe up from the cat to
see it, down to go back. The photo never leaves the phone and Orbit.

STATUS then has `"pho":<key>` (0 = no photo) and `"spin":0..4`. If a photo
did not arrive, `"phoerr"` says why: `data` (a piece missing), `jpeg` (could
not decode), `size` (too big), `busy` (the last one was still decoding).
Orbit notifies STATUS as soon as `pho` or `phoerr` changes.

The photo screen follows the normal screen-off timer; a new photo counts as
activity, like a setting change.

## Versioning

`v` is the protocol version. Add new keys freely; the app ignores keys it does
not know. Bump `v` only for a change that would break an older app.

Orbit can't be reached while its screen is fully off (Bluetooth is off then
to save the battery), so `wake` only works while the screen is still on. The
app tells the user to touch Orbit when it has lost the connection.

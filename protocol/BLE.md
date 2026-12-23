# Orbit Bluetooth protocol (v1)

How the Orbit phone app (`app/`) talks to Orbit over Bluetooth Low Energy.
The firmware side is [../CatFace/ble.h](../CatFace/ble.h).
It replaces the Wi-Fi website: Orbit no longer has to run a Wi-Fi network and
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
| MUSIC | `4f520004-3508-4858-912b-5322d6695a8f` | write, notify |
| ART | `4f520005-3508-4858-912b-5322d6695a8f` | write, write without response |

### STATUS (Orbit -> phone)

A JSON object. Before the PIN is accepted on this connection it holds only:

```json
{"v":1,"auth":0}
{"v":1,"auth":0,"err":"pin"}     // last PIN was wrong
{"v":1,"auth":0,"err":"wait"}    // 5 wrong PINs: locked for 30 s
```

After the PIN, it is the same JSON the website's `/api/status` returned, plus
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
| `bye` | the phone is done; Orbit may disconnect |

Everything but `pin` is ignored until the PIN was accepted on this
connection. The PIN is the same as the website's (WEB_PIN).

When a phone stays connected for 1.5 s without the right PIN, Orbit shows the
PIN big on its own screen ("Type this code in the app"), with a hint if the last
try was wrong. An app that saved the PIN sends it at once, so this screen never
appears then. Once unlocked, the cat looks happy and chirps; the app then sets
Orbit's clock by itself.

## Music

Orbit shows what the phone plays (YouTube Music or any other player): cover,
song, artist and back / play-pause / skip buttons. A new song comes up on
its own screen for about a minute (MUSIC_SHOW_S), then the screen goes dark.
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

**ART** writes: the cover as a baseline JPEG of exactly 200 x 200 pixels,
at most 48 KB (about 10-15 KB at quality 80), in pieces. Numbers are
little endian.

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
buttons as AMS remote commands. AMS has no cover, so Orbit shows a note.
If pairing gets stuck after reflashing Orbit, forget Orbit-Cat in the
iPhone's Bluetooth settings and connect again.

## Versioning

`v` is the protocol version. Add new keys freely; the app ignores keys it does
not know. Bump `v` only for a change that would break an older app.

Orbit can't be reached while its screen is fully off (Bluetooth is off then
to save the battery), so `wake` only works while the screen is still on. The
app tells the user to touch Orbit when it has lost the connection.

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

## Versioning

`v` is the protocol version. Add new keys freely; the app ignores keys it does
not know. Bump `v` only for a change that would break an older app.

Orbit can't be reached while its screen is fully off (Bluetooth is off then
to save the battery), so `wake` only works while the screen is still on. The
app tells the user to touch Orbit when it has lost the connection.

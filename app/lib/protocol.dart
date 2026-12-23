// Orbit Bluetooth protocol v1. Keep in step with protocol/BLE.md and
// CatFace/ble.h in this repository.

const orbitName = 'Orbit-Cat';
const serviceUuid = '4f520001-3508-4858-912b-5322d6695a8f';
const statusUuid = '4f520002-3508-4858-912b-5322d6695a8f';
const commandUuid = '4f520003-3508-4858-912b-5322d6695a8f';

/// Labels for the settings, by the index Orbit uses.
const brightnessLabels = ['1', '2', '3', '4', '5'];
const sleepLabels = ['1 min', '2 min', '5 min', '10 min', '30 min', 'Never'];
const moodLabels = [
  'Normal', 'Sleepy', 'Asleep', 'Happy', 'Annoyed', 'Startled', 'Being petted', 'Dizzy', 'Tired',
];

/// One STATUS message from Orbit.
class OrbitStatus {
  final bool authed;
  final String? error; // "pin" or "wait"
  final int percent; // -1 = unknown
  final bool charging;
  final bool usb;
  final int millivolts;
  final int brightness;
  final int sleep;
  final bool hearing;
  final String time;
  final int mood;
  final int fullInMinutes; // -1 = not known or not charging

  const OrbitStatus({
    this.authed = false,
    this.error,
    this.percent = -1,
    this.charging = false,
    this.usb = false,
    this.millivolts = 0,
    this.brightness = 3,
    this.sleep = 2,
    this.hearing = true,
    this.time = '',
    this.mood = 0,
    this.fullInMinutes = -1,
  });

  factory OrbitStatus.fromJson(Map<String, dynamic> j) {
    int i(String k, int d) => (j[k] is num) ? (j[k] as num).toInt() : d;
    return OrbitStatus(
      authed: i('auth', 0) == 1,
      error: j['err'] as String?,
      percent: i('percent', -1),
      charging: i('charging', 0) == 1,
      usb: i('usb', 0) == 1,
      millivolts: i('mv', 0),
      brightness: i('brightness', 3).clamp(0, 4),
      sleep: i('sleep', 2).clamp(0, 5),
      hearing: i('hearing', 1) == 1,
      time: (j['time'] as String?) ?? '',
      mood: i('mood', 0),
      fullInMinutes: i('fullin', -1),
    );
  }

  String get moodLabel => mood >= 0 && mood < moodLabels.length ? moodLabels[mood] : '?';

  /// "Full in 1 h 20 min", or null when not charging / not known.
  String? get fullInLabel {
    if (!charging || fullInMinutes < 0) return null;
    if (fullInMinutes == 0) return 'Almost full';
    final h = fullInMinutes ~/ 60, m = fullInMinutes % 60;
    return 'Full in ${h > 0 ? '$h h ' : ''}$m min';
  }

  String get powerLabel => charging ? 'Charging' : (usb ? 'Plugged in' : 'On battery');
}

/// Command texts (phone -> Orbit).
class Cmd {
  static String pin(String p) => 'pin=$p';
  static String brightness(int i) => 'brightness=$i';
  static String sleep(int i) => 'sleep=$i';
  static String hearing(bool on) => 'hearing=${on ? 1 : 0}';
  static String time(DateTime now) =>
      'time=${now.millisecondsSinceEpoch ~/ 1000},${now.timeZoneOffset.inMinutes}';
  static const bye = 'bye';
}

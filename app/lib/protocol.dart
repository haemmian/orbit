// Orbit Bluetooth protocol v1. Keep in step with protocol/BLE.md and
// CatFace/ble.h in this repository.

const orbitName = 'Orbit-Cat';
const serviceUuid = '4f520001-3508-4858-912b-5322d6695a8f';
const statusUuid = '4f520002-3508-4858-912b-5322d6695a8f';
const commandUuid = '4f520003-3508-4858-912b-5322d6695a8f';
const otaUuid = '4f520004-3508-4858-912b-5322d6695a8f'; // firmware bytes (write without response)
const photoUuid = '4f520008-3508-4858-912b-5322d6695a8f'; // photo JPEG pieces (Orbit 1.4 and later)
const musicUuid = '4f520006-3508-4858-912b-5322d6695a8f'; // song text; Orbit asks "need=art" here
const artUuid = '4f520007-3508-4858-912b-5322d6695a8f'; // song cover JPEG pieces

/// Song covers are square JPEGs of this many pixels; they fill Orbit's screen.
const coverSize = 464;
const coverMaxBytes = 96 * 1024; // CatFace/music.h JPG_MAX

/// How long a new song stays on Orbit's screen (musicshow=0..3).
const musicShowLabels = ['30 s', '1 min', '2 min', '5 min'];

/// Orbit's photos are square JPEGs of this many pixels (CatFace/photo_ui.h PHOTO_N).
const photoSize = 464;

/// Largest photo JPEG Orbit takes (CatFace/photo.h JPG_MAX).
const photoMaxBytes = 160 * 1024;

/// How the photo moves on Orbit, by the number Orbit uses (spin=0..4).
const spinLabels = ['Still', 'Slow', 'Medium', 'Fast', 'Stay upright'];

/// Bytes Orbit takes before it says "go on" (ota.h WINDOW).
const otaWindow = 16384;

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
  final String firmware; // e.g. "1.1", "" = too old for wireless updates
  final int firmwareBuild; // 0 = too old for wireless updates
  final bool onTrial; // a new version just started and checks itself
  final int lastReset; // why Orbit last restarted (ESP reset reason), 0 = unknown
  final int photoKey; // the photo Orbit shows, 0 = none
  final int spin; // 0..4, see spinLabels
  final String? photoError; // why the last photo did not arrive
  final int musicShow; // 0..3, see musicShowLabels; -1 = this Orbit has no such setting
  final int musicSpin; // 0..4 like spin, how the song cover moves; -1 = not on this Orbit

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
    this.firmware = '',
    this.firmwareBuild = 0,
    this.onTrial = false,
    this.lastReset = 0,
    this.photoKey = 0,
    this.spin = 1,
    this.photoError,
    this.musicShow = -1,
    this.musicSpin = -1,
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
      firmware: (j['fw'] as String?) ?? '',
      firmwareBuild: i('fwb', 0),
      onTrial: i('trial', 0) == 1,
      lastReset: i('rst', 0),
      photoKey: i('pho', 0),
      spin: i('spin', 1).clamp(0, 4),
      photoError: j['phoerr'] as String?,
      musicShow: i('musicshow', -1).clamp(-1, 3),
      musicSpin: i('mspin', -1).clamp(-1, 4),
    );
  }

  /// The mood as a sentence for people, e.g. "Your cat is happy to see you."
  String get moodSentence => switch (mood) {
        0 => 'Your cat is awake and looking around.',
        1 => 'Your cat is getting sleepy.',
        2 => 'Your cat is asleep.',
        3 => 'Your cat is happy to see you!',
        4 => 'Your cat is annoyed. Turn it the right way up!',
        5 => 'Your cat just got a fright.',
        6 => 'Your cat is being petted.',
        7 => 'Your cat is dizzy. Give it a moment.',
        8 => 'Your cat is tired. Its battery is low.',
        _ => 'Your cat is here.',
      };

  /// Sleepy or asleep: the app offers a WAKE UP button.
  bool get canWake => mood == 1 || mood == 2;

  /// Low and not plugged in (same rule as on Orbit).
  bool get lowBattery => percent >= 0 && percent <= 15 && !usb;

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
  static const wake = 'wake=1';
  static String hearing(bool on) => 'hearing=${on ? 1 : 0}';
  static String time(DateTime now) =>
      'time=${now.millisecondsSinceEpoch ~/ 1000},${now.timeZoneOffset.inMinutes}';
  static const bye = 'bye';
  static String otaBegin(int size, String md5) => 'ota=begin,$size,$md5';
  static const otaEnd = 'ota=end';
  static const otaCancel = 'ota=cancel';
  static String spin(int i) => 'spin=$i';
  static const removePhoto = 'photo=0';
  static String musicShow(int i) => 'musicshow=$i';
  static String musicSpin(int i) => 'mspin=$i';
}

/// Update progress from a STATUS message (keys ota, got, otaerr).
/// Why Orbit last restarted, in a few words (only shown after a failed update).
String resetLabel(int r) => switch (r) {
      4 => 'it crashed',
      5 || 6 || 7 => 'it got stuck',
      9 => 'the battery dipped',
      3 => 'it restarted itself',
      _ => 'code $r',
    };

class OtaProgress {
  final int state; // 0 idle, 1 receiving, 2 done (restarting), -1 failed
  final int got;
  final String? error;
  const OtaProgress(this.state, this.got, this.error);

  static OtaProgress? fromJson(Map<String, dynamic> j) {
    if (j['ota'] is! num) return null;
    return OtaProgress((j['ota'] as num).toInt(), (j['got'] as num?)?.toInt() ?? 0, j['otaerr'] as String?);
  }

  /// Why it stopped, for people.
  static String reason(String? e) => switch (e) {
        'battery' => 'Orbit\'s battery is too low for an update. Plug it in and try again.',
        'lost' || 'timeout' => 'The phone and Orbit lost each other. Keep the app open and the phone close, then try again.',
        'check' || 'md5' || 'short' || 'data' => 'The new version did not arrive in one piece. Try again.',
        'busy' || 'trial' => 'Orbit is still busy with the last update. Wait a minute and try again.',
        'cancel' => 'The update was stopped.',
        'nothing' => 'Orbit did not receive anything. The phone may remember an older Orbit. '
            'On an iPhone: Settings > Bluetooth > Orbit-Cat > (i) > Forget This Device. '
            'On Android: turn Bluetooth off and on. Then open the app again and try once more.',
        _ => 'The update stopped${e == null ? '' : ' ($e)'}. Try again.',
      };
}

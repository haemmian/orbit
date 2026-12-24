import 'dart:async';
import 'dart:convert';
import 'dart:io' show Platform;
import 'dart:math';

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:shared_preferences/shared_preferences.dart';
import 'package:universal_ble/universal_ble.dart';

import 'cover_lookup.dart';
import 'firmware.dart';
import 'protocol.dart';

enum LinkState {
  bluetoothOff, // Bluetooth is off or not allowed
  idle, // not connected, not looking
  scanning, // looking for Orbit
  connecting,
  needPin, // connected, waiting for the PIN
  ready, // connected and unlocked
}

/// The one Bluetooth link to Orbit. Screens listen to it and call its methods.
class OrbitLink extends ChangeNotifier {
  LinkState state = LinkState.idle;
  OrbitStatus status = const OrbitStatus();
  String? message; // short line for the user, e.g. "Wrong PIN"
  final List<BleDevice> found = [];

  // ---- wireless update ----
  FirmwareImage? bundledFirmware; // the version this app carries
  bool updating = false;
  double updateProgress = 0; // 0..1
  String? updateMessage; // result or problem, shown on the UPDATE card
  bool updateFailed = false;
  int? _expectBuild; // build Orbit should run after the restart
  bool _awaitRestart = false; // Orbit said "done" but has not restarted yet
  OtaProgress? _ota;
  final _statusTick = StreamController<void>.broadcast();
  int _statusCount = 0; // STATUS messages so far (to tell new news from old)

  BleDevice? _device;
  BleCharacteristic? _status;
  BleCharacteristic? _command;
  BleCharacteristic? _otaData;
  BleCharacteristic? _photo;
  BleCharacteristic? _music, _art; // iPhone: Orbit asks for song covers here
  StreamSubscription? _musicSub;
  final _covers = CoverLookup();
  bool _sendingCover = false;

  // ---- photo ----
  bool sendingPhoto = false;
  double photoProgress = 0; // 0..1
  StreamSubscription? _scanSub, _connSub, _valueSub, _availSub;
  Timer? _scanTimer, _retryTimer;
  String? _savedId, _savedPin;
  bool _userDisconnected = false;

  // ---- iPhone in the background ----
  // Orbit turns Bluetooth off while its screen is dark, so the link drops all
  // the time. A timer can't bring it back while the app sleeps in the
  // background, so on the iPhone we leave a standing "connect when you see
  // it" request with iOS (no timeout, costs the phone next to nothing). iOS
  // connects as soon as Orbit wakes and wakes the app for it
  // (UIBackgroundModes bluetooth-central), even if it was asleep.
  // Not possible after the app is swiped away: iOS drops it on purpose then.
  bool _standing = false;
  StreamSubscription? _standbySub;
  String? _standbyId;
  DateTime? _standbyAt;
  static const _bg = MethodChannel('orbit/background');
  static bool get _ios => !kIsWeb && Platform.isIOS;
  bool _clockSent = false; // the clock is set once per connection, by itself

  static const _kDevice = 'orbit.device';
  static const _kPin = 'orbit.pin';

  Future<void> init() async {
    final prefs = await SharedPreferences.getInstance();
    _savedId = prefs.getString(_kDevice);
    _savedPin = prefs.getString(_kPin);
    bundledFirmware = await FirmwareImage.bundled();

    _availSub = UniversalBle.availabilityStream.listen(_onAvailability);
    final a = await UniversalBle.getBluetoothAvailabilityState();
    _onAvailability(a);
    // Start looking right away, so nobody has to press a button.
    if (a == AvailabilityState.poweredOn) {
      _standby();
      findOrbit();
    }
  }

  bool get hasSavedOrbit => _savedId != null;

  void _onAvailability(AvailabilityState a) {
    if (a == AvailabilityState.poweredOn) {
      if (state == LinkState.bluetoothOff) {
        message = null;
        _set(LinkState.idle);
        _standby();
        findOrbit();
      }
    } else if (a == AvailabilityState.poweredOff ||
        a == AvailabilityState.unauthorized ||
        a == AvailabilityState.unsupported) {
      _standing = false;
      _cleanupLink();
      message = a == AvailabilityState.unauthorized
          ? 'Allow Bluetooth for Orbit in your phone settings.'
          : a == AvailabilityState.unsupported
              ? 'This phone has no Bluetooth LE.'
              : 'Turn Bluetooth on to reach Orbit.';
      _set(LinkState.bluetoothOff);
    }
  }

  // ---- finding Orbit ---------------------------------------------------------

  /// Look for Orbits nearby. Connects by itself to the one used last time.
  Future<void> findOrbit() async {
    if (state == LinkState.scanning || state == LinkState.connecting) return;
    _userDisconnected = false;
    message = null;
    try {
      await UniversalBle.requestPermissions();
    } catch (_) {
      message = 'Orbit needs the Bluetooth permission to find your cat.';
      _set(LinkState.idle);
      return;
    }
    found.clear();
    _set(LinkState.scanning);
    _scanSub?.cancel();
    _scanSub = UniversalBle.scanStream.listen((d) {
      if (found.every((f) => f.deviceId != d.deviceId)) {
        found.add(d);
        notifyListeners();
      }
      // The Orbit used last time, or (first time) the first Orbit that shows up.
      if (d.deviceId == _savedId || _savedId == null) connect(d);
    });
    try {
      await UniversalBle.startScan(
        scanFilter: ScanFilter(withServices: [serviceUuid]),
        platformConfig: PlatformConfig(android: AndroidOptions(legacy: true)),
      );
    } catch (e) {
      message = 'Could not start looking: $e';
      _set(LinkState.idle);
      return;
    }
    _scanTimer?.cancel();
    _scanTimer = Timer(const Duration(seconds: 12), () async {
      if (state != LinkState.scanning) return;
      await _stopScan();
      message = found.isEmpty
          ? 'No Orbit found yet. Touch Orbit\'s screen so it wakes up, then tap Find Orbit.'
          : null;
      _set(LinkState.idle);
      _scheduleRetry();
    });
  }

  Future<void> _stopScan() async {
    _scanTimer?.cancel();
    await _scanSub?.cancel();
    _scanSub = null;
    try {
      await UniversalBle.stopScan();
    } catch (_) {}
  }

  // ---- connecting ------------------------------------------------------------

  /// [already]: iOS connected it by itself (standing request), skip connecting.
  Future<void> connect(BleDevice d, {bool already = false}) async {
    if (state == LinkState.connecting || state == LinkState.needPin || state == LinkState.ready) {
      return;
    }
    // Set the state before the first await: two callers (two scan results, or
    // the scan and iOS's own reconnect) must never both get past the check
    // above. That happened, and Orbit got the PIN twice (24 Dec crash).
    _set(LinkState.connecting);
    await _stopScan();
    _retryTimer?.cancel();
    _device = d;
    _clockSent = false;
    final bgTask = await _beginBackground('connect');
    try {
      _connSub?.cancel();
      _connSub = d.connectionStream.listen((connected) {
        if (!connected) _onLost();
      });
      if (!already) await d.connect(timeout: const Duration(seconds: 15));
      await d.discoverServices();
      if (!kIsWeb && Platform.isAndroid) {
        try {
          await d.requestMtu(247); // a whole STATUS fits in one notification
        } catch (_) {}
      }
      _status = await d.getCharacteristic(statusUuid, service: serviceUuid);
      _command = await d.getCharacteristic(commandUuid, service: serviceUuid);
      try {
        _otaData = await d.getCharacteristic(otaUuid, service: serviceUuid);
      } catch (_) {
        _otaData = null; // an older Orbit without wireless updates
      }
      try {
        _photo = await d.getCharacteristic(photoUuid, service: serviceUuid);
      } catch (_) {
        _photo = null; // Orbit 1.3 or older: no photos yet
      }
      // iPhone: Orbit gets the song from the iPhone itself (Apple Media Service),
      // but no cover. It asks us ("need=art") and we look the cover up online.
      // On Android the music link (OrbitMusicService.kt) sends the real cover.
      _musicSub?.cancel();
      _musicSub = null;
      _music = _art = null;
      if (!kIsWeb && Platform.isIOS) {
        try {
          _music = await d.getCharacteristic(musicUuid, service: serviceUuid);
          _art = await d.getCharacteristic(artUuid, service: serviceUuid);
          _musicSub = _music!.onValueReceived.listen(_onMusicBytes);
          await _music!.notifications.subscribe();
        } catch (_) {
          _music = _art = null; // an Orbit without music
        }
      }
      _valueSub?.cancel();
      _valueSub = _status!.onValueReceived.listen(_onStatusBytes);
      await _status!.notifications.subscribe();

      final prefs = await SharedPreferences.getInstance();
      _savedId = d.deviceId;
      await prefs.setString(_kDevice, d.deviceId);

      _set(LinkState.needPin);
      // Without a saved code, Orbit shows the code on its own screen now.
      if (_savedPin != null) {
        await _write(Cmd.pin(_savedPin!));
      } else {
        await _readStatus();
      }
    } catch (e) {
      message = 'Could not connect to Orbit. Is it awake?';
      _cleanupLink();
      _set(LinkState.idle);
      _scheduleRetry();
    } finally {
      _endBackground(bgTask);
    }
  }

  /// iPhone: leave a standing connect request with iOS for the saved Orbit.
  void _standby() {
    if (!_ios || _savedId == null || _userDisconnected) return;
    final id = _savedId!;
    if (_standbyId != id) {
      _standbySub?.cancel();
      _standbyId = id;
      _standbySub = UniversalBle.connectionStream(id).listen((connected) {
        if (connected) {
          _standing = false;
          // iOS found Orbit by itself (maybe while the app slept): set the link up
          if (state == LinkState.idle || state == LinkState.scanning) {
            debugPrint('orbit link: iOS connected Orbit by itself');
            connect(BleDevice(deviceId: id, name: 'Orbit-Cat'), already: true);
          }
        } else {
          Future.microtask(_standby); // link dropped (Orbit went dark): ask again at once
        }
      });
    }
    if (_standing) return;
    // never a tight loop if iOS refuses straight away
    final now = DateTime.now();
    if (_standbyAt != null && now.difference(_standbyAt!) < const Duration(seconds: 2)) return;
    _standbyAt = now;
    _standing = true;
    debugPrint('orbit link: standing connect request with iOS');
    UniversalBle.connect(id, autoConnect: true, timeout: const Duration(days: 30)).catchError((e) {
      _standing = false;
    });
  }

  /// Asks iOS for up to ~30 s more time in the background, so a cover found
  /// while the app sleeps still gets looked up and sent. No-op elsewhere.
  Future<int?> _beginBackground(String why) async {
    if (!_ios) return null;
    try {
      return await _bg.invokeMethod<int>('begin', why);
    } catch (_) {
      return null; // an app without the native part
    }
  }

  void _endBackground(int? id) {
    if (id == null) return;
    _bg.invokeMethod('end', id).catchError((_) {});
  }

  void _onLost() {
    _awaitRestart = false; // Orbit restarted: the next status is from the version it runs now
    if (state == LinkState.idle ||
        state == LinkState.bluetoothOff ||
        state == LinkState.connecting) {
      return; // connect() handles its own failures
    }
    final wasReady = state == LinkState.ready;
    _cleanupLink();
    message = _expectBuild != null
        ? null // restarting after an update: the UPDATE card says so
        : wasReady
            ? 'Orbit\'s screen turned off, so it can\'t hear the phone. Touch Orbit or pick it up, and the app connects again by itself.'
            : null;
    _set(LinkState.idle);
    _statusTick.add(null); // a running update notices at once
    _standby();
    _scheduleRetry();
  }

  /// Orbit stops Bluetooth when its screen goes off. Look again now and then,
  /// so the app is back as soon as the cat wakes up.
  void _scheduleRetry() {
    if (_userDisconnected || _savedId == null) return;
    _retryTimer?.cancel();
    _retryTimer = Timer(const Duration(seconds: 5), () {
      if (state == LinkState.idle) findOrbit();
    });
  }

  void _cleanupLink() {
    _valueSub?.cancel();
    _connSub?.cancel();
    _valueSub = _connSub = null;
    _musicSub?.cancel();
    _musicSub = null;
    _status = _command = _otaData = _photo = _music = _art = null;
  }

  Future<void> disconnect() async {
    _userDisconnected = true;
    _standing = false;
    _retryTimer?.cancel();
    await _stopScan();
    final d = _device;
    if (_command != null) {
      try {
        await _write(Cmd.bye);
      } catch (_) {}
    }
    _cleanupLink();
    try {
      await d?.disconnect();
    } catch (_) {}
    message = null;
    _set(LinkState.idle);
  }

  /// Forget this Orbit and its PIN (e.g. to pair another one).
  Future<void> forget() async {
    await disconnect();
    final prefs = await SharedPreferences.getInstance();
    await prefs.remove(_kDevice);
    await prefs.remove(_kPin);
    _savedId = _savedPin = null;
    status = const OrbitStatus();
    notifyListeners();
  }

  // ---- talking -----------------------------------------------------------------

  void _onStatusBytes(Uint8List bytes) {
    Map<String, dynamic> j;
    try {
      j = jsonDecode(utf8.decode(bytes)) as Map<String, dynamic>;
    } catch (_) {
      _readStatus(); // cut off by a small MTU: a read is never cut
      return;
    }
    _ota = OtaProgress.fromJson(j);
    _statusCount++;
    // While an update runs Orbit sends short messages without battery etc.:
    // keep the last full status then.
    if (j.containsKey('percent') || (j['auth'] as num?)?.toInt() != 1) {
      status = OrbitStatus.fromJson(j);
      _checkUpdateResult();
    }
    _statusTick.add(null);
    if (status.authed) {
      message = null;
      if (state != LinkState.ready) _set(LinkState.ready);
      if (!_clockSent) {
        _clockSent = true;
        setClock(); // Orbit's watch is always right, nobody has to think about it
      }
    } else {
      if (status.error == 'pin') {
        message = 'That code was not right. Look at Orbit\'s screen and try again.';
        _forgetPin();
      } else if (status.error == 'wait') {
        message = 'Too many tries. Wait 30 seconds, then try again.';
      }
      _set(LinkState.needPin);
    }
    notifyListeners();
  }

  Future<void> _readStatus() async {
    try {
      final v = await _status?.read();
      if (v != null) _onStatusBytes(v);
    } catch (_) {}
  }

  Future<void> _write(String text) async {
    final c = _command;
    if (c == null) return;
    await c.write(utf8.encode(text), withResponse: true);
  }

  Future<void> sendPin(String pin) async {
    _savedPin = pin;
    final prefs = await SharedPreferences.getInstance();
    await prefs.setString(_kPin, pin); // kept if Orbit accepts it
    await _write(Cmd.pin(pin));
  }

  Future<void> _forgetPin() async {
    _savedPin = null;
    final prefs = await SharedPreferences.getInstance();
    await prefs.remove(_kPin);
  }

  Future<void> setBrightness(int i) => _send(Cmd.brightness(i));
  Future<void> setSleep(int i) => _send(Cmd.sleep(i));
  Future<void> setHearing(bool on) => _send(Cmd.hearing(on));
  Future<void> wakeCat() => _send(Cmd.wake);
  Future<void> setClock() => _send(Cmd.time(DateTime.now()));
  Future<void> setSpin(int i) => _send(Cmd.spin(i));
  Future<void> removePhoto() => _send(Cmd.removePhoto);
  Future<void> setMusicShow(int i) => _send(Cmd.musicShow(i));
  Future<void> setMusicSpin(int i) => _send(Cmd.musicSpin(i));

  // ---- song covers (iPhone) ------------------------------------------------------

  /// "need=art\nt=<title>\na=<artist>" from Orbit: find the cover, send it.
  /// Orbit asks a few times per song (the app may have been asleep), and says
  /// "art=ok" / "art=bad" after each cover.
  void _onMusicBytes(Uint8List bytes) async {
    final text = utf8.decode(bytes, allowMalformed: true);
    if (text.startsWith('art=')) {
      final w = _artWait;
      _artWait = null;
      if (w != null && !w.isCompleted) w.complete(text.startsWith('art=ok'));
      return;
    }
    if (!text.startsWith('need=art')) return;
    String title = '', artist = '';
    for (final line in text.split('\n')) {
      if (line.startsWith('t=')) title = line.substring(2);
      if (line.startsWith('a=')) artist = line.substring(2);
    }
    debugPrint('orbit cover: Orbit asks for "$title" by "$artist"');
    if (title.isEmpty || _sendingCover || sendingPhoto) return;
    _sendingCover = true;
    final bgTask = await _beginBackground('cover');
    try {
      final jpg = await _covers.find(title, artist);
      if (state != LinkState.ready) return;
      if (jpg == null) {
        debugPrint('orbit cover: none found');
        await _music?.write(utf8.encode('c=0\nf=$title'), withResponse: true); // stop asking
        return;
      }
      debugPrint('orbit cover: found, ${jpg.length} bytes, sending');
      var ok = await _sendCover(jpg, careful: false);
      if (ok == false && state == LinkState.ready) ok = await _sendCover(jpg, careful: true);
      debugPrint('orbit cover: Orbit says ${ok == null ? "nothing" : ok ? "ok" : "broken"}');
      // null: an Orbit that doesn't answer "art=" yet; tell it anyway
      if (ok != false) await _music?.write(utf8.encode('c=$_lastCoverKey\nf=$title'), withResponse: true);
    } catch (e) {
      // offline, or the link went away: Orbit asks again in a moment
      debugPrint('orbit cover: failed: $e');
      try {
        await _music?.write(utf8.encode('c=x\nf=$title'), withResponse: true); // for Orbit's log
      } catch (_) {}
    } finally {
      _sendingCover = false;
      _endBackground(bgTask);
    }
  }

  Completer<bool>? _artWait;
  int _lastCoverKey = 0;

  /// Sends the cover to ART. true = Orbit decoded it, false = it arrived
  /// broken, null = no answer (an older Orbit, or the link went away).
  Future<bool?> _sendCover(Uint8List jpg, {required bool careful}) async {
    final art = _art;
    if (art == null) return null;
    // iPhones pick their own MTU (usually 185): small pieces always fit
    const piece = 170;
    final key = 1 + Random().nextInt(0x7ffffffe);
    _lastCoverKey = key;
    Uint8List le(int v) => Uint8List.fromList([v & 255, (v >> 8) & 255, (v >> 16) & 255, (v >> 24) & 255]);
    final wait = _artWait = Completer<bool>();
    await art.write(Uint8List.fromList([0x42, ...le(key), ...le(jpg.length)]), withResponse: true); // 'B'
    var n = 0;
    for (var off = 0; off < jpg.length; off += piece) {
      if (state != LinkState.ready || sendingPhoto) return null;
      final end = min(off + piece, jpg.length);
      // Every 8th piece (careful: every piece) waits for Orbit, so the phone never runs ahead.
      await art.write(Uint8List.fromList([0x44, ...le(off), ...jpg.sublist(off, end)]),
          withResponse: careful || ++n % 8 == 0);
    }
    await art.write(Uint8List.fromList([0x45, ...le(key)]), withResponse: true); // 'E'
    try {
      return await wait.future.timeout(const Duration(seconds: 5));
    } on TimeoutException {
      return null;
    }
  }

  // ---- photo ---------------------------------------------------------------------

  /// This Orbit can show photos (firmware 1.4 or later).
  bool get canShowPhotos => _photo != null;

  /// Send a photo ([jpg]: photoSize x photoSize JPEG) to Orbit. Returns null
  /// when Orbit shows it, else a sentence for the person. The photo goes
  /// straight to Orbit over Bluetooth and nowhere else.
  Future<String?> sendPhoto(Uint8List jpg) async {
    if (sendingPhoto) return 'A photo is on its way already.';
    if (state != LinkState.ready || _photo == null) {
      return 'Orbit is not connected. Touch Orbit so it wakes up, then try again.';
    }
    if (jpg.length > photoMaxBytes) return 'This photo is too big for Orbit. Try another one.';
    sendingPhoto = true;
    photoProgress = 0;
    notifyListeners();
    final android = !kIsWeb && Platform.isAndroid;
    if (android) {
      try {
        await UniversalBle.requestConnectionPriority(_device!.deviceId, BleConnectionPriority.highPerformance);
      } catch (_) {}
    }
    String? problem;
    try {
      // Fast first; if a piece got lost, once more slowly (every piece confirmed).
      problem = await _sendPhotoOnce(jpg, careful: false);
      if (problem == 'data') {
        photoProgress = 0;
        notifyListeners();
        problem = await _sendPhotoOnce(jpg, careful: true);
      }
    } catch (_) {
      problem = 'lost';
    }
    if (android && _device != null) {
      try {
        await UniversalBle.requestConnectionPriority(_device!.deviceId, BleConnectionPriority.balanced);
      } catch (_) {}
    }
    sendingPhoto = false;
    notifyListeners();
    return switch (problem) {
      null => null,
      'lost' => 'The phone and Orbit lost each other. Keep the phone close to Orbit and try again.',
      'busy' => 'Orbit is still busy with the last photo. Try again in a moment.',
      'size' => 'This photo is too big for Orbit. Try another one.',
      _ => 'The photo did not arrive in one piece. Try again.',
    };
  }

  Future<String?> _sendPhotoOnce(Uint8List jpg, {required bool careful}) async {
    final d = _device, c = _photo;
    if (d == null || c == null) return 'lost';
    var mtu = 23;
    try {
      mtu = await d.requestMtu(247);
    } catch (_) {}
    final piece = (mtu - 3 - 5).clamp(15, 239);
    final key = 1 + Random().nextInt(999999);
    Uint8List le(int v) => Uint8List.fromList([v & 255, (v >> 8) & 255, (v >> 16) & 255, (v >> 24) & 255]);

    await c.write(Uint8List.fromList([0x42, ...le(key), ...le(jpg.length)]), withResponse: true); // 'B'
    var n = 0;
    for (var off = 0; off < jpg.length; off += piece) {
      if (state != LinkState.ready) return 'lost';
      final end = min(off + piece, jpg.length);
      final bytes = Uint8List.fromList([0x44, ...le(off), ...jpg.sublist(off, end)]); // 'D'
      // Every 16th piece waits for Orbit's answer, so the phone never runs ahead.
      final confirm = careful || ++n % 16 == 0;
      await c.write(bytes, withResponse: confirm);
      if (confirm) {
        photoProgress = end / jpg.length;
        notifyListeners();
      }
    }
    await c.write(Uint8List.fromList([0x45, ...le(key)]), withResponse: true); // 'E'
    photoProgress = 1;
    notifyListeners();
    // Orbit decodes and saves it, then tells us in STATUS (an error only counts
    // if it came after this photo ended).
    final seen = _statusCount;
    final ok = await _waitFor(
        () =>
            status.photoKey == key ||
            (status.photoError != null && _statusCount > seen) ||
            state != LinkState.ready,
        const Duration(seconds: 15));
    if (state != LinkState.ready) return 'lost';
    if (status.photoKey == key) return null;
    if (!ok) {
      await _readStatus();
      if (status.photoKey == key) return null;
    }
    return status.photoError ?? 'data';
  }

  Future<void> _send(String text) async {
    try {
      await _write(text);
    } catch (e) {
      message = 'Orbit did not get that. Try again.';
      notifyListeners();
    }
  }

  // ---- wireless update -----------------------------------------------------------

  /// Orbit can update over the air and this app has a newer version for it.
  bool get updateAvailable {
    final f = bundledFirmware;
    return f != null &&
        _otaData != null &&
        status.firmwareBuild > 0 &&
        f.build > status.firmwareBuild &&
        !updating;
  }

  /// Wait until [ok] is true after a STATUS message, or give up.
  Future<bool> _waitFor(bool Function() ok, Duration limit) async {
    if (ok()) return true;
    final done = Completer<bool>();
    final sub = _statusTick.stream.listen((_) {
      if (!done.isCompleted && ok()) done.complete(true);
    });
    final t = Timer(limit, () {
      if (!done.isCompleted) done.complete(false);
    });
    final r = await done.future;
    t.cancel();
    await sub.cancel();
    return r;
  }

  bool get _otaFailed => _ota?.state == -1;

  /// Orbit restarts after an update; the app reconnects by itself.
  bool get restartingAfterUpdate => _expectBuild != null;

  /// Send [img] to Orbit. Orbit writes it into its spare slot and only
  /// switches over once all of it arrived and checks out; if anything goes
  /// wrong it keeps the version it has.
  Future<void> updateFirmware(FirmwareImage img) async {
    final d = _device, data = _otaData;
    if (updating || d == null || data == null || state != LinkState.ready) return;
    updating = true;
    updateFailed = false;
    updateProgress = 0;
    updateMessage = 'Getting ready...';
    _ota = null;
    notifyListeners();

    String? problem;
    try {
      var mtu = 23;
      try {
        mtu = await d.requestMtu(247);
      } catch (_) {}
      final chunk = (mtu - 3).clamp(20, 244);
      if (!kIsWeb && Platform.isAndroid) {
        try {
          await UniversalBle.requestConnectionPriority(d.deviceId, BleConnectionPriority.highPerformance);
        } catch (_) {}
      }

      await _write(Cmd.otaBegin(img.size, img.md5Hex));
      if (!await _waitFor(() => _ota != null && _ota!.state != 0, const Duration(seconds: 10)) ||
          _otaFailed) {
        throw _OtaStop(_ota?.error ?? 'timeout');
      }

      updateMessage = 'Sending the new version to Orbit...';
      for (var off = 0; off < img.size; off += otaWindow) {
        final end = (off + otaWindow).clamp(0, img.size);
        final sends = <Future<void>>[];
        for (var p = off; p < end; p += chunk) {
          final q = (p + chunk).clamp(0, end);
          sends.add(data.write(img.bytes.sublist(p, q), withResponse: false));
        }
        // A write the phone can't deliver (e.g. it remembers an older list of
        // Orbit's characteristics) can hang forever: give up after a while.
        var sent = true;
        try {
          await Future.wait(sends).timeout(const Duration(seconds: 20));
        } on TimeoutException {
          sent = false;
        }
        // Orbit says "got it" after writing each window to its memory.
        final ok = sent &&
            await _waitFor(
                () => _otaFailed || (_ota?.got ?? 0) >= end || state != LinkState.ready,
                const Duration(seconds: 15));
        if (state != LinkState.ready) throw _OtaStop('lost');
        if (_otaFailed) throw _OtaStop(_ota?.error ?? 'timeout');
        // Nothing at all arrived: the phone writes to the wrong place.
        if (!ok) throw _OtaStop(off == 0 ? 'nothing' : 'timeout');
        updateProgress = end / img.size;
        notifyListeners();
      }

      updateMessage = 'Orbit is checking the new version...';
      notifyListeners();
      await _write(Cmd.otaEnd);
      final ok = await _waitFor(() => _ota?.state == 2 || _otaFailed, const Duration(seconds: 20));
      if (!ok || _otaFailed) throw _OtaStop(_ota?.error ?? 'timeout');

      _expectBuild = img.build;
      _awaitRestart = true; // the old version still answers for ~2.5 s: don't judge yet
      updateProgress = 1;
      updateMessage = 'Orbit is restarting with the new version. This takes a moment...';
    } on _OtaStop catch (e) {
      problem = OtaProgress.reason(e.code);
      try {
        await _write(Cmd.otaCancel);
      } catch (_) {}
    } catch (e) {
      problem = OtaProgress.reason('lost');
    }
    if (!kIsWeb && Platform.isAndroid) {
      try {
        await UniversalBle.requestConnectionPriority(d.deviceId, BleConnectionPriority.balanced);
      } catch (_) {}
    }
    updating = false;
    if (problem != null) {
      updateFailed = true;
      updateMessage = '$problem Orbit still works as before.';
    }
    notifyListeners();
  }

  /// After the restart: did Orbit keep the new version?
  void _checkUpdateResult() {
    final want = _expectBuild;
    if (_awaitRestart) return;
    if (want == null || !status.authed || status.firmwareBuild == 0) return;
    if (status.firmwareBuild >= want) {
      if (status.onTrial) {
        updateMessage = 'Orbit started the new version and is checking that all is well...';
      } else {
        _expectBuild = null;
        updateFailed = false;
        updateMessage = 'Done! Orbit now runs version ${status.firmware}.';
      }
    } else {
      _expectBuild = null;
      updateFailed = true;
      updateMessage = 'The new version did not start properly, so Orbit went back to '
          'version ${status.firmware}. Nothing is broken.'
          '${status.lastReset > 0 ? ' (Why: ${resetLabel(status.lastReset)}.)' : ''}';
    }
  }

  void _set(LinkState s) {
    state = s;
    notifyListeners();
  }

  @override
  void dispose() {
    _availSub?.cancel();
    _standbySub?.cancel();
    _scanTimer?.cancel();
    _retryTimer?.cancel();
    _scanSub?.cancel();
    _cleanupLink();
    _statusTick.close();
    super.dispose();
  }
}

class _OtaStop implements Exception {
  final String code;
  _OtaStop(this.code);
}

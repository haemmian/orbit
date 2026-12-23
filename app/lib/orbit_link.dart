import 'dart:async';
import 'dart:convert';
import 'dart:io' show Platform;

import 'package:flutter/foundation.dart';
import 'package:shared_preferences/shared_preferences.dart';
import 'package:universal_ble/universal_ble.dart';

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
  OtaProgress? _ota;
  final _statusTick = StreamController<void>.broadcast();

  BleDevice? _device;
  BleCharacteristic? _status;
  BleCharacteristic? _command;
  BleCharacteristic? _otaData;
  StreamSubscription? _scanSub, _connSub, _valueSub, _availSub;
  Timer? _scanTimer, _retryTimer;
  String? _savedId, _savedPin;
  bool _userDisconnected = false;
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
    if (a == AvailabilityState.poweredOn) findOrbit();
  }

  bool get hasSavedOrbit => _savedId != null;

  void _onAvailability(AvailabilityState a) {
    if (a == AvailabilityState.poweredOn) {
      if (state == LinkState.bluetoothOff) {
        message = null;
        _set(LinkState.idle);
        findOrbit();
      }
    } else if (a == AvailabilityState.poweredOff ||
        a == AvailabilityState.unauthorized ||
        a == AvailabilityState.unsupported) {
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

  Future<void> connect(BleDevice d) async {
    if (state == LinkState.connecting || state == LinkState.needPin || state == LinkState.ready) {
      return;
    }
    await _stopScan();
    _retryTimer?.cancel();
    _device = d;
    _clockSent = false;
    _set(LinkState.connecting);
    try {
      _connSub?.cancel();
      _connSub = d.connectionStream.listen((connected) {
        if (!connected) _onLost();
      });
      await d.connect(timeout: const Duration(seconds: 15));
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
    }
  }

  void _onLost() {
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
    _status = _command = _otaData = null;
  }

  Future<void> disconnect() async {
    _userDisconnected = true;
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
        await Future.wait(sends);
        // Orbit says "got it" after writing each window to its memory.
        final ok = await _waitFor(
            () => _otaFailed || (_ota?.got ?? 0) >= end || state != LinkState.ready,
            const Duration(seconds: 15));
        if (state != LinkState.ready) throw _OtaStop('lost');
        if (!ok || _otaFailed) throw _OtaStop(_ota?.error ?? 'timeout');
        updateProgress = end / img.size;
        notifyListeners();
      }

      updateMessage = 'Orbit is checking the new version...';
      notifyListeners();
      await _write(Cmd.otaEnd);
      final ok = await _waitFor(() => _ota?.state == 2 || _otaFailed, const Duration(seconds: 20));
      if (!ok || _otaFailed) throw _OtaStop(_ota?.error ?? 'timeout');

      _expectBuild = img.build;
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
          'version ${status.firmware}. Nothing is broken.';
    }
  }

  void _set(LinkState s) {
    state = s;
    notifyListeners();
  }

  @override
  void dispose() {
    _availSub?.cancel();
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

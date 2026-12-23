import 'dart:convert';
import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:orbit_app/firmware.dart';
import 'package:orbit_app/protocol.dart';

Uint8List fakeBin(String marker, {int first = 0xE9}) {
  final b = Uint8List(200000);
  b[0] = first;
  b.setAll(120000, ascii.encode(marker));
  return b;
}

void main() {
  test('reads build and version from CatFace firmware', () {
    final f = FirmwareImage.parse(fakeBin('ORBITFW|CatFace|7|1.4|'))!;
    expect(f.build, 7);
    expect(f.version, '1.4');
    expect(f.md5Hex.length, 32);
  });

  test('refuses files that are not CatFace firmware', () {
    expect(FirmwareImage.parse(fakeBin('nothing here')), isNull);
    expect(FirmwareImage.parse(fakeBin('ORBITFW|CatFace|7|1.4|', first: 0x00)), isNull);
    expect(FirmwareImage.parse(Uint8List(10)), isNull);
  });

  test('status carries the firmware version', () {
    final s = OrbitStatus.fromJson({'auth': 1, 'percent': 50, 'fw': '1.1', 'fwb': 2, 'trial': 1});
    expect(s.firmware, '1.1');
    expect(s.firmwareBuild, 2);
    expect(s.onTrial, true);
    expect(OrbitStatus.fromJson({'auth': 1}).firmwareBuild, 0);
  });

  test('update progress and plain-language reasons', () {
    final p = OtaProgress.fromJson({'auth': 1, 'ota': 1, 'got': 16384})!;
    expect(p.state, 1);
    expect(p.got, 16384);
    expect(OtaProgress.fromJson({'auth': 1}), isNull);
    expect(OtaProgress.reason('battery'), contains('battery'));
    expect(Cmd.otaBegin(1000, 'ab'), 'ota=begin,1000,ab');
  });
}

// Orbit firmware files for wireless updates.
//
// The app carries one CatFace firmware (assets/firmware/orbit.bin, put there
// by the GitHub Actions build). A .bin only counts as Orbit firmware when it
// holds the marker text from CatFace/version.h:
//   ORBITFW|CatFace|<build>|<version>|
import 'dart:convert';
import 'dart:typed_data';

import 'package:crypto/crypto.dart';
import 'package:flutter/services.dart' show rootBundle;

class FirmwareImage {
  final Uint8List bytes;
  final int build;
  final String version;
  final String md5Hex;

  FirmwareImage._(this.bytes, this.build, this.version) : md5Hex = md5.convert(bytes).toString();

  int get size => bytes.length;

  static final _marker = ascii.encode('ORBITFW|CatFace|');

  /// Reads a .bin. Null if it is not CatFace firmware.
  static FirmwareImage? parse(Uint8List bytes) {
    // ESP32 app images start with 0xE9.
    if (bytes.length < 100000 || bytes[0] != 0xE9) return null;
    final at = _indexOf(bytes, _marker);
    if (at < 0) return null;
    final end = (at + 64).clamp(0, bytes.length);
    final text = latin1.decode(bytes.sublist(at, end), allowInvalid: true);
    final parts = text.split('|'); // ORBITFW, CatFace, build, version, ...
    if (parts.length < 5) return null;
    final build = int.tryParse(parts[2]);
    if (build == null || build <= 0) return null;
    return FirmwareImage._(bytes, build, parts[3]);
  }

  /// The firmware shipped inside this app, or null when the app has none.
  static Future<FirmwareImage?> bundled() async {
    try {
      final data = await rootBundle.load('assets/firmware/orbit.bin');
      return parse(data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes));
    } catch (_) {
      return null;
    }
  }

  static int _indexOf(Uint8List h, List<int> n) {
    outer:
    for (var i = 0; i + n.length <= h.length; i++) {
      if (h[i] != n[0]) continue;
      for (var k = 1; k < n.length; k++) {
        if (h[i + k] != n[k]) continue outer;
      }
      return i;
    }
    return -1;
  }
}

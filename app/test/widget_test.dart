import 'package:orbit_app/app_version.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:orbit_app/protocol.dart';

void main() {
  test('parses a locked status', () {
    final s = OrbitStatus.fromJson({'v': 1, 'auth': 0, 'err': 'pin'});
    expect(s.authed, false);
    expect(s.error, 'pin');
  });

  test('parses a full status', () {
    final s = OrbitStatus.fromJson({
      'v': 1, 'auth': 1, 'percent': 82, 'charging': 0, 'usb': 1, 'mv': 3984,
      'brightness': 3, 'sleep': 5, 'hearing': 0, 'time': '14:05, 23.12.2026', 'mood': 3,
    });
    expect(s.authed, true);
    expect(s.percent, 82);
    expect(s.powerLabel, 'Plugged in');
    expect(s.hearing, false);
    expect(s.moodLabel, 'Happy');
    expect(s.fullInLabel, isNull); // not charging
  });

  test('time to full while charging', () {
    final s = OrbitStatus.fromJson({'auth': 1, 'charging': 1, 'fullin': 80});
    expect(s.fullInLabel, 'Full in 1 h 20 min');
    expect(OrbitStatus.fromJson({'auth': 1, 'charging': 1, 'fullin': -1}).fullInLabel, isNull);
  });

  test('plain words for people', () {
    final s = OrbitStatus.fromJson({'auth': 1, 'percent': 9, 'usb': 0, 'mood': 3});
    expect(s.moodSentence, contains('happy'));
    expect(s.lowBattery, true);
    expect(OrbitStatus.fromJson({'auth': 1, 'percent': 9, 'usb': 1}).lowBattery, false);
  });

  test('builds commands', () {
    expect(Cmd.pin('1020'), 'pin=1020');
    expect(Cmd.hearing(true), 'hearing=1');
    final t = DateTime.fromMillisecondsSinceEpoch(1798034700000);
    expect(Cmd.time(t), startsWith('time=1798034700,'));
  });

  test('wake button only when sleepy or asleep', () {
    expect(OrbitStatus.fromJson({'auth': 1, 'mood': 2}).canWake, true);
    expect(OrbitStatus.fromJson({'auth': 1, 'mood': 1}).canWake, true);
    expect(OrbitStatus.fromJson({'auth': 1, 'mood': 3}).canWake, false);
    expect(Cmd.wake, 'wake=1');
  });

  test('version line', () {
    expect(versionsLine('', 0), appVersionLabel);
    expect(versionsLine('1.3', 4), '$appVersionLabel  ·  Orbit 1.3 (build 4)');
  });
}

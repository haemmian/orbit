import 'dart:io' show Platform;

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'style.dart';

/// "Music on Orbit": Orbit shows the song that plays on the phone (YouTube
/// Music or any player) with back, play and skip buttons.
///
/// Android: needs "notification access" for Orbit once; the music link
/// (OrbitMusicService.kt) then runs by itself, also with the app closed.
/// iPhone: Orbit asks the iPhone directly (Apple Media Service), nothing to
/// turn on here; the iPhone asks to pair once.
class MusicCard extends StatefulWidget {
  const MusicCard({super.key});

  @override
  State<MusicCard> createState() => _MusicCardState();
}

class _MusicCardState extends State<MusicCard> with WidgetsBindingObserver {
  static const _ch = MethodChannel('orbit/music');
  bool? _allowed; // null = not known yet

  bool get _android => !kIsWeb && Platform.isAndroid;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _check();
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    super.dispose();
  }

  // Back from the phone's settings: look again
  @override
  void didChangeAppLifecycleState(AppLifecycleState s) {
    if (s == AppLifecycleState.resumed) _check();
  }

  Future<void> _check() async {
    if (!_android) return;
    try {
      final a = await _ch.invokeMethod<bool>('isAllowed');
      if (mounted) setState(() => _allowed = a ?? false);
    } catch (_) {}
  }

  @override
  Widget build(BuildContext context) {
    const bold = TextStyle(color: ink, fontWeight: FontWeight.w700);
    const small = TextStyle(color: Colors.black54);
    if (!_android) {
      return const SlantCard(
        title: 'MUSIC',
        light: true,
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text('When your iPhone plays a song, Orbit shows it with back, play and skip buttons.', style: bold),
          SizedBox(height: 6),
          Text('The first time, your iPhone asks to pair with Orbit-Cat. Tap Pair. '
              'Keep this app open so Orbit finds the phone again after its screen was dark. '
              'Song covers only come with Android phones.', style: small),
        ]),
      );
    }
    final on = _allowed == true;
    return SlantCard(
      title: 'MUSIC',
      light: true,
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Text(
            on
                ? 'On. When a song plays (YouTube Music or any music app), Orbit shows it with its cover and back, play and skip buttons.'
                : 'Orbit can show the song you play, with its cover and back, play and skip buttons.',
            style: bold),
        const SizedBox(height: 10),
        if (!on) ...[
          BigButton('SHOW MUSIC ON ORBIT', redButton: true, onPressed: () => _ch.invokeMethod('openSettings')),
          const SizedBox(height: 8),
          const Text('Your phone opens a page: turn on "Orbit", then come back here.', style: small),
          const SizedBox(height: 6),
          const Text('Is the switch grey? Open App info, tap the three dots at the top right, '
              'choose "Allow restricted settings", and try again.', style: small),
          TextButton(
            onPressed: () => _ch.invokeMethod('openAppInfo'),
            style: TextButton.styleFrom(padding: EdgeInsets.zero),
            child: const Text('Open App info', style: TextStyle(color: ink, decoration: TextDecoration.underline)),
          ),
        ] else
          const Text('A new song shows for about a minute, then Orbit\'s screen goes dark. '
              'Touch Orbit to see it again.', style: small),
      ]),
    );
  }
}

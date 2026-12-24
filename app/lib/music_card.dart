import 'dart:io' show Platform;

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'orbit_link.dart';
import 'photo_page.dart' show SpinChoice;
import 'protocol.dart';
import 'style.dart';

/// "Music on Orbit": Orbit shows the song that plays on the phone (YouTube
/// Music or any player) with back, play and skip buttons.
///
/// Android: needs "notification access" for Orbit once; the music link
/// (OrbitMusicService.kt) then runs by itself, also with the app closed.
/// iPhone: Orbit asks the iPhone directly (Apple Media Service), nothing to
/// turn on here; the iPhone asks to pair once.
class MusicCard extends StatefulWidget {
  final OrbitLink link;
  const MusicCard({super.key, required this.link});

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
    final show = widget.link.status.musicShow;
    // How long a new song stays on Orbit's screen (Orbit 1.6 and later)
    final showTime = show < 0
        ? const SizedBox.shrink()
        : Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
            const SizedBox(height: 12),
            const Text('A song stays on the screen for', style: bold),
            const SizedBox(height: 6),
            Wrap(spacing: 6, runSpacing: 6, children: [
              for (var i = 0; i < musicShowLabels.length; i++)
                ChoiceChip(
                  label: Text(musicShowLabels[i]),
                  selected: show == i,
                  onSelected: (_) => widget.link.setMusicShow(i),
                  selectedColor: red,
                  backgroundColor: Colors.white,
                  labelStyle: TextStyle(color: show == i ? Colors.white : ink, fontWeight: FontWeight.w700),
                  shape: const RoundedRectangleBorder(),
                  showCheckmark: false,
                ),
            ]),
            const SizedBox(height: 4),
            const Text('Then the screen goes dark. Touch Orbit to see the song again.', style: small),
            if (widget.link.status.musicSpin >= 0) ...[
              const SizedBox(height: 12),
              const Text('The cover moves', style: bold),
              const SizedBox(height: 6),
              SpinChoice(value: widget.link.status.musicSpin, onChanged: widget.link.setMusicSpin),
              const SizedBox(height: 4),
              const Text('The title and the buttons stay in place. A moving cover uses a little more battery.',
                  style: small),
            ],
          ]);
    if (!_android) {
      return SlantCard(
        title: 'MUSIC',
        light: true,
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          const Text('When your iPhone plays a song, Orbit shows it with its cover and back, play and skip buttons.',
              style: bold),
          const SizedBox(height: 6),
          const Text('The first time, your iPhone asks to pair with Orbit-Cat. Tap Pair. '
              'This app can stay in the background, but don\'t swipe it away, or Orbit '
              'gets no covers until you open it again. '
              'The app finds the cover online from the song\'s title and artist.', style: small),
          showTime,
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
        ],
        showTime,
      ]),
    );
  }
}

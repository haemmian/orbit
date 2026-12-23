import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'music_card.dart';
import 'app_version.dart';
import 'orbit_link.dart';
import 'photo_page.dart';
import 'protocol.dart';
import 'style.dart';

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  final link = OrbitLink()..init();
  runApp(OrbitApp(link: link));
}

class OrbitApp extends StatelessWidget {
  final OrbitLink link;
  const OrbitApp({super.key, required this.link});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Orbit',
      debugShowCheckedModeBanner: false,
      theme: orbitTheme(),
      home: HomePage(link: link),
    );
  }
}

class HomePage extends StatelessWidget {
  final OrbitLink link;
  const HomePage({super.key, required this.link});

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      body: SafeArea(
        child: ListenableBuilder(
          listenable: link,
          builder: (context, _) {
            final Widget body = switch (link.state) {
              LinkState.ready => Dashboard(link: link),
              LinkState.needPin => PinView(link: link),
              _ => ConnectView(link: link),
            };
            return ListView(
              padding: const EdgeInsets.fromLTRB(18, 18, 18, 30),
              children: [
                const Center(child: Logo()),
                const SizedBox(height: 26),
                body,
                if (link.state != LinkState.ready) ...[
                  const SizedBox(height: 18),
                  const Center(
                    child: Text(appVersionLabel, style: TextStyle(color: Colors.white54, fontSize: 12)),
                  ),
                ],
              ],
            );
          },
        ),
      ),
    );
  }
}

// ---- not connected ------------------------------------------------------------

class ConnectView extends StatelessWidget {
  final OrbitLink link;
  const ConnectView({super.key, required this.link});

  @override
  Widget build(BuildContext context) {
    final busy = link.state == LinkState.scanning || link.state == LinkState.connecting;
    final line = switch (link.state) {
      LinkState.scanning => 'Looking for Orbit...',
      LinkState.connecting => 'Connecting...',
      LinkState.bluetoothOff => link.message ?? 'Bluetooth is off.',
      _ when link.restartingAfterUpdate =>
        'Orbit is restarting with its new version. The app finds it again by itself.',
      _ => link.message ??
          (link.hasSavedOrbit
              ? 'Touch Orbit\'s screen so the cat wakes up. The app finds it by itself.'
              : 'Touch Orbit\'s screen so the cat wakes up, and hold it next to the phone.'),
    };
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        SlantCard(
          title: link.hasSavedOrbit ? 'YOUR CAT' : 'MEET YOUR CAT',
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(line),
              const SizedBox(height: 14),
              Row(children: [
                BigButton(busy ? 'SEARCHING' : 'FIND ORBIT',
                    onPressed: busy || link.state == LinkState.bluetoothOff ? null : link.findOrbit),
                const SizedBox(width: 16),
                if (busy) const SizedBox(width: 26, height: 26, child: CircularProgressIndicator(color: Colors.white)),
              ]),
            ],
          ),
        ),
        if (link.found.length > 1 && link.state != LinkState.connecting)
          SlantCard(
            title: 'NEARBY',
            light: true,
            child: Column(children: [
              for (final d in link.found)
                ListTile(
                  contentPadding: EdgeInsets.zero,
                  leading: const Icon(Icons.pets, color: red),
                  title: Text(d.name ?? orbitName, style: const TextStyle(color: ink, fontWeight: FontWeight.w800)),
                  subtitle: Text(_closeness(d.rssi), style: const TextStyle(color: Colors.black54)),
                  trailing: const Icon(Icons.chevron_right, color: ink),
                  onTap: () => link.connect(d),
                ),
            ]),
          ),
        const HowToCard(),
      ],
    );
  }
}

/// "Right next to you" etc. instead of dBm numbers.
String _closeness(int? rssi) {
  if (rssi == null) return 'Nearby';
  if (rssi > -60) return 'Right next to you';
  if (rssi > -80) return 'Close by';
  return 'Further away';
}

// ---- PIN ----------------------------------------------------------------------

class PinView extends StatefulWidget {
  final OrbitLink link;
  const PinView({super.key, required this.link});

  @override
  State<PinView> createState() => _PinViewState();
}

class _PinViewState extends State<PinView> {
  final _pin = TextEditingController();

  @override
  void dispose() {
    _pin.dispose();
    super.dispose();
  }

  void _open() {
    if (_pin.text.isNotEmpty) widget.link.sendPin(_pin.text);
  }

  void _changed(String v) {
    if (v.length == 4) _open(); // no need to press a button
  }

  @override
  Widget build(BuildContext context) {
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      SlantCard(
        title: 'SAY HELLO',
        light: true,
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          const Text('Orbit now shows a code on its screen. Type it here. You only do this once.'),
          const SizedBox(height: 10),
          TextField(
            controller: _pin,
            autofocus: true,
            keyboardType: TextInputType.number,
            inputFormatters: [FilteringTextInputFormatter.digitsOnly],
            textAlign: TextAlign.center,
            style: const TextStyle(color: ink, fontSize: 30, letterSpacing: 12),
            decoration: const InputDecoration(
              counterText: '',
              filled: true,
              fillColor: Colors.white,
              border: OutlineInputBorder(borderRadius: BorderRadius.zero),
            ),
            maxLength: 4,
            onChanged: _changed,
            onSubmitted: (_) => _open(),
          ),
          const SizedBox(height: 14),
          BigButton('GO', redButton: true, onPressed: _open),
          if (widget.link.message != null) ...[
            const SizedBox(height: 10),
            Text(widget.link.message!, style: const TextStyle(color: red, fontWeight: FontWeight.w700)),
          ],
        ]),
      ),
      TextButton(onPressed: widget.link.disconnect, child: const Text('Cancel', style: TextStyle(color: paper))),
    ]);
  }
}

// ---- connected ------------------------------------------------------------------

class Dashboard extends StatelessWidget {
  final OrbitLink link;
  const Dashboard({super.key, required this.link});

  @override
  Widget build(BuildContext context) {
    final s = link.status;
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      SlantCard(
        title: 'YOUR CAT',
        light: true,
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text(s.moodSentence, style: const TextStyle(fontWeight: FontWeight.w700, fontSize: 17)),
          if (s.canWake) ...[
            const SizedBox(height: 12),
            BigButton('WAKE UP', redButton: true, onPressed: link.wakeCat),
          ],
        ]),
      ),
      const MusicCard(),
      PhotoCard(link: link),
      if (s.lowBattery)
        const SlantCard(
          title: 'HUNGRY',
          child: Text('The battery is almost empty. Plug Orbit into a USB-C charger for a while.',
              style: TextStyle(fontWeight: FontWeight.w800)),
        ),
      SlantCard(
        title: 'BATTERY',
        child: Row(
          mainAxisAlignment: MainAxisAlignment.spaceBetween,
          crossAxisAlignment: CrossAxisAlignment.end,
          children: [
            Text(s.percent < 0 ? '--' : '${s.percent}%',
                style: const TextStyle(fontFamily: display, fontSize: 64, height: 1, color: Colors.white)),
            Column(crossAxisAlignment: CrossAxisAlignment.end, children: [
              Text(s.powerLabel, style: const TextStyle(fontWeight: FontWeight.w800)),
              if (s.fullInLabel != null) Text(s.fullInLabel!, style: const TextStyle(fontWeight: FontWeight.w700)),
            ]),
          ],
        ),
      ),
      SlantCard(
        title: 'SETTINGS',
        light: true,
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          const Text('Screen brightness', style: TextStyle(fontWeight: FontWeight.w700)),
          Row(children: [
            const Icon(Icons.brightness_low, color: ink),
            Expanded(child: _BrightnessSlider(value: s.brightness, onDone: link.setBrightness)),
            const Icon(Icons.brightness_high, color: ink),
          ]),
          const Text('Cat goes to sleep after', style: TextStyle(fontWeight: FontWeight.w700)),
          const SizedBox(height: 6),
          Wrap(spacing: 6, runSpacing: 6, children: [
            for (var i = 0; i < sleepLabels.length; i++)
              ChoiceChip(
                label: Text(sleepLabels[i]),
                selected: s.sleep == i,
                onSelected: (_) => link.setSleep(i),
                selectedColor: red,
                backgroundColor: Colors.white,
                labelStyle: TextStyle(color: s.sleep == i ? Colors.white : ink, fontWeight: FontWeight.w700),
                shape: const RoundedRectangleBorder(),
                showCheckmark: false,
              ),
          ]),
          const SizedBox(height: 4),
          const Text('Shorter saves battery. "Never" keeps the screen on.', style: TextStyle(color: Colors.black54)),
          const SizedBox(height: 8),
          SwitchListTile(
            contentPadding: EdgeInsets.zero,
            value: s.hearing,
            onChanged: link.setHearing,
            activeThumbColor: red,
            title: const Text('React to sounds', style: TextStyle(color: ink, fontWeight: FontWeight.w700)),
            subtitle: const Text('The cat jumps when you clap', style: TextStyle(color: Colors.black54)),
          ),
        ]),
      ),
      SlantCard(
        title: 'CLOCK',
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text(s.time.isEmpty
              ? 'Setting Orbit\'s clock from your phone...'
              : 'Orbit\'s clock: ${s.time}. It is set from your phone by itself.'),
          const SizedBox(height: 8),
          TextButton(
            onPressed: link.setClock,
            style: TextButton.styleFrom(padding: EdgeInsets.zero),
            child: const Text('Set it again', style: TextStyle(color: Colors.white, decoration: TextDecoration.underline)),
          ),
        ]),
      ),
      if (link.updateAvailable || link.updating || link.updateMessage != null) UpdateCard(link: link),
      const HowToCard(),
      if (link.message != null) Text(link.message!, style: const TextStyle(color: red)),
      Padding(
        padding: const EdgeInsets.only(top: 6),
        child: Text(versionsLine(s.firmware, s.firmwareBuild),
            style: const TextStyle(color: Colors.white54, fontSize: 12)),
      ),
      Row(mainAxisAlignment: MainAxisAlignment.spaceBetween, children: [
        TextButton(onPressed: link.disconnect, child: const Text('Disconnect', style: TextStyle(color: paper))),
        TextButton(
          onPressed: () async {
            final ok = await showDialog<bool>(
              context: context,
              builder: (c) => AlertDialog(
                title: const Text('Forget this Orbit?'),
                content: const Text('The app forgets this Orbit and its code. You can find it again any time.'),
                actions: [
                  TextButton(onPressed: () => Navigator.pop(c, false), child: const Text('Keep')),
                  TextButton(onPressed: () => Navigator.pop(c, true), child: const Text('Forget')),
                ],
              ),
            );
            if (ok == true) link.forget();
          },
          child: const Text('Forget Orbit', style: TextStyle(color: Colors.white54)),
        ),
      ]),
    ]);
  }
}

/// "A new version for your cat": one button, a progress bar, plain words.
class UpdateCard extends StatelessWidget {
  final OrbitLink link;
  const UpdateCard({super.key, required this.link});

  Future<void> _start(BuildContext context) async {
    final f = link.bundledFirmware;
    if (f == null) return;
    final ok = await showDialog<bool>(
      context: context,
      builder: (c) => AlertDialog(
        title: const Text('Update Orbit?'),
        content: const Text('This takes about two minutes. Keep this app open and the phone next to Orbit '
            'until it is done.\n\nIf something interrupts it, nothing breaks: Orbit simply keeps the version it has.'),
        actions: [
          TextButton(onPressed: () => Navigator.pop(c, false), child: const Text('Not now')),
          TextButton(onPressed: () => Navigator.pop(c, true), child: const Text('Update')),
        ],
      ),
    );
    if (ok == true) link.updateFirmware(f);
  }

  @override
  Widget build(BuildContext context) {
    final f = link.bundledFirmware;
    final pct = (link.updateProgress * 100).round();
    return SlantCard(
      title: 'UPDATE',
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        if (link.updating) ...[
          Text(link.updateMessage ?? 'Updating...', style: const TextStyle(fontWeight: FontWeight.w700)),
          const SizedBox(height: 10),
          Row(children: [
            Expanded(
              child: LinearProgressIndicator(
                value: link.updateProgress,
                minHeight: 10,
                color: Colors.white,
                backgroundColor: Colors.white24,
              ),
            ),
            const SizedBox(width: 12),
            Text('$pct%', style: const TextStyle(fontFamily: display, fontSize: 24, color: Colors.white)),
          ]),
          const SizedBox(height: 8),
          const Text('Keep the app open and the phone close to Orbit.'),
        ] else ...[
          if (link.updateMessage != null) ...[
            Text(link.updateMessage!, style: const TextStyle(fontWeight: FontWeight.w800)),
            const SizedBox(height: 10),
          ],
          if (link.updateAvailable && f != null) ...[
            Text('A new version for your cat is ready (${f.version}).'),
            const SizedBox(height: 12),
            BigButton(link.updateFailed ? 'TRY AGAIN' : 'UPDATE ORBIT', onPressed: () => _start(context)),
          ],
        ],
      ]),
    );
  }
}

/// The few gestures Orbit knows, in plain words. Folded away until tapped.
class HowToCard extends StatelessWidget {
  const HowToCard({super.key});

  static const _tips = [
    (Icons.touch_app, 'Wake the cat', 'Touch the screen, or pick Orbit up and hold it upright.'),
    (Icons.favorite, 'Pet the cat', 'Slowly stroke the screen, or rest a finger on it. It closes its eyes and hearts float up.'),
    (Icons.swipe_down, 'Menu', 'Swipe down: Settings, Website and Battery. Tap a block to open it.'),
    (Icons.swipe_left, 'Watch', 'Swipe left from the cat. Swipe right to come back.'),
    (Icons.music_note, 'Music', 'A new song on the phone shows on Orbit for a minute. Swipe right from the cat to see it again.'),
    (Icons.photo, 'Photo', 'Send a photo from the app. Swipe up from the cat to see it, down to go back.'),
    (Icons.swipe_up, 'Back', 'Swipe up on any menu page. Pages also go back by themselves.'),
    (Icons.screen_rotation, 'Play', 'Tilt Orbit and the eyes follow. Shake it and it gets dizzy.'),
    (Icons.battery_charging_full, 'Charge', 'Plug in any USB-C charger. A sad cat with a red battery means "feed me".'),
  ];

  @override
  Widget build(BuildContext context) {
    return SlantCard(
      title: 'HOW TO',
      light: true,
      child: Theme(
        data: Theme.of(context).copyWith(dividerColor: Colors.transparent),
        child: ExpansionTile(
          tilePadding: EdgeInsets.zero,
          childrenPadding: EdgeInsets.zero,
          iconColor: ink,
          collapsedIconColor: ink,
          title: const Text('How to play with your cat', style: TextStyle(color: ink, fontWeight: FontWeight.w800)),
          children: [
            for (final t in _tips)
              ListTile(
                contentPadding: EdgeInsets.zero,
                leading: Icon(t.$1, color: red),
                title: Text(t.$2, style: const TextStyle(color: ink, fontWeight: FontWeight.w800)),
                subtitle: Text(t.$3, style: const TextStyle(color: Colors.black87)),
              ),
          ],
        ),
      ),
    );
  }
}

/// Moves with the finger, sends to Orbit when let go.
class _BrightnessSlider extends StatefulWidget {
  final int value;
  final ValueChanged<int> onDone;
  const _BrightnessSlider({required this.value, required this.onDone});

  @override
  State<_BrightnessSlider> createState() => _BrightnessSliderState();
}

class _BrightnessSliderState extends State<_BrightnessSlider> {
  double? _drag;

  @override
  Widget build(BuildContext context) {
    return Slider(
      value: _drag ?? widget.value.toDouble(),
      min: 0,
      max: 4,
      divisions: 4,
      onChanged: (v) => setState(() => _drag = v),
      onChangeEnd: (v) {
        widget.onDone(v.round());
        setState(() => _drag = null);
      },
    );
  }
}

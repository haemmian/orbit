import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'orbit_link.dart';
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
      _ => link.message ??
          (link.hasSavedOrbit
              ? 'Wake Orbit up (touch it or pick it up), then tap below.'
              : 'Wake Orbit up and keep it close to the phone.'),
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
        if (link.found.isNotEmpty && link.state != LinkState.connecting)
          SlantCard(
            title: 'NEARBY',
            light: true,
            child: Column(children: [
              for (final d in link.found)
                ListTile(
                  contentPadding: EdgeInsets.zero,
                  leading: const Icon(Icons.pets, color: red),
                  title: Text(d.name ?? orbitName, style: const TextStyle(color: ink, fontWeight: FontWeight.w800)),
                  subtitle: Text(d.rssi != null ? 'Signal ${d.rssi} dBm' : d.deviceId,
                      style: const TextStyle(color: Colors.black54)),
                  trailing: const Icon(Icons.chevron_right, color: ink),
                  onTap: () => link.connect(d),
                ),
            ]),
          ),
      ],
    );
  }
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

  @override
  Widget build(BuildContext context) {
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      SlantCard(
        title: 'PIN',
        light: true,
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          const Text('Enter the PIN shown in Orbit\'s Settings.'),
          const SizedBox(height: 10),
          TextField(
            controller: _pin,
            autofocus: true,
            obscureText: true,
            keyboardType: TextInputType.number,
            inputFormatters: [FilteringTextInputFormatter.digitsOnly],
            textAlign: TextAlign.center,
            style: const TextStyle(color: ink, fontSize: 30, letterSpacing: 12),
            decoration: const InputDecoration(
              filled: true,
              fillColor: Colors.white,
              border: OutlineInputBorder(borderRadius: BorderRadius.zero),
            ),
            onSubmitted: (_) => _open(),
          ),
          const SizedBox(height: 14),
          BigButton('OPEN', redButton: true, onPressed: _open),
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
              Text('${(s.millivolts / 1000).toStringAsFixed(2)} V', style: const TextStyle(color: Colors.white70)),
            ]),
          ],
        ),
      ),
      SlantCard(
        title: 'THE CAT',
        light: true,
        child: Text('Mood: ${s.moodLabel}', style: const TextStyle(fontWeight: FontWeight.w700)),
      ),
      SlantCard(
        title: 'SETTINGS',
        light: true,
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text('Brightness ${s.brightness + 1}/5', style: const TextStyle(fontWeight: FontWeight.w700)),
          _BrightnessSlider(value: s.brightness, onDone: link.setBrightness),
          const Text('Screen off after', style: TextStyle(fontWeight: FontWeight.w700)),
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
          const SizedBox(height: 8),
          SwitchListTile(
            contentPadding: EdgeInsets.zero,
            value: s.hearing,
            onChanged: link.setHearing,
            activeThumbColor: red,
            title: const Text('Hearing', style: TextStyle(color: ink, fontWeight: FontWeight.w700)),
            subtitle: const Text('React to claps and loud sounds', style: TextStyle(color: Colors.black54)),
          ),
        ]),
      ),
      SlantCard(
        title: 'CLOCK',
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text(s.time.isEmpty ? 'Orbit does not know the time yet.' : 'Orbit thinks it is ${s.time}.'),
          const SizedBox(height: 12),
          BigButton('SET CLOCK FROM PHONE', onPressed: link.setClock),
        ]),
      ),
      if (link.message != null) Text(link.message!, style: const TextStyle(color: red)),
      Row(mainAxisAlignment: MainAxisAlignment.spaceBetween, children: [
        TextButton(onPressed: link.disconnect, child: const Text('Disconnect', style: TextStyle(color: paper))),
        TextButton(
          onPressed: () async {
            final ok = await showDialog<bool>(
              context: context,
              builder: (c) => AlertDialog(
                title: const Text('Forget this Orbit?'),
                content: const Text('The app forgets this Orbit and its PIN. You can find it again any time.'),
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

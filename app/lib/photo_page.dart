import 'dart:typed_data';
import 'dart:ui' as ui;

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:image/image.dart' as img;
import 'package:image_picker/image_picker.dart';

import 'orbit_link.dart';
import 'protocol.dart';
import 'style.dart';

/// "Photo on Orbit": choose a picture, move and zoom it under a round window
/// (the part outside is dimmed), pick how it turns, and send it.
///
/// The photo is cut and shrunk here on the phone and goes to Orbit over
/// Bluetooth only. No online service sees it.
class PhotoCard extends StatelessWidget {
  final OrbitLink link;
  const PhotoCard({super.key, required this.link});

  Future<void> _choose(BuildContext context) async {
    final picked = await ImagePicker().pickImage(
      source: ImageSource.gallery,
      maxWidth: 2000, // plenty for a 464-pixel circle, and quick to work with
      maxHeight: 2000,
      imageQuality: 95,
    );
    if (picked == null || !context.mounted) return;
    final bytes = await picked.readAsBytes();
    ui.Image picture;
    try {
      final codec = await ui.instantiateImageCodec(bytes);
      picture = (await codec.getNextFrame()).image;
    } catch (_) {
      if (context.mounted) {
        ScaffoldMessenger.of(context)
            .showSnackBar(const SnackBar(content: Text('The phone could not open this picture. Try another one.')));
      }
      return;
    }
    if (!context.mounted) return;
    await Navigator.of(context).push(MaterialPageRoute(builder: (_) => PhotoPage(link: link, picture: picture)));
  }

  @override
  Widget build(BuildContext context) {
    final s = link.status;
    return SlantCard(
      title: 'PHOTO',
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        if (!link.canShowPhotos)
          const Text('Update Orbit first (see UPDATE below), then you can send it photos.')
        else ...[
          const Text('Send a photo to Orbit. It shows round and turns slowly like a record. '
              'On Orbit, swipe up from the cat to see it.'),
          const SizedBox(height: 12),
          BigButton(s.photoKey != 0 ? 'NEW PHOTO' : 'CHOOSE A PHOTO', onPressed: () => _choose(context)),
          if (s.photoKey != 0) ...[
            const SizedBox(height: 14),
            const Text('How it moves', style: TextStyle(fontWeight: FontWeight.w700)),
            const SizedBox(height: 6),
            SpinChoice(value: s.spin, onChanged: link.setSpin, dark: true),
            const SizedBox(height: 4),
            TextButton(
              onPressed: link.removePhoto,
              style: TextButton.styleFrom(padding: EdgeInsets.zero),
              child: const Text('Remove the photo from Orbit',
                  style: TextStyle(color: Colors.white, decoration: TextDecoration.underline)),
            ),
          ],
        ],
      ]),
    );
  }
}

/// Still / Slow / Medium / Fast / Stay upright.
class SpinChoice extends StatelessWidget {
  final int value;
  final ValueChanged<int> onChanged;
  final bool dark; // on a red card
  const SpinChoice({super.key, required this.value, required this.onChanged, this.dark = false});

  @override
  Widget build(BuildContext context) {
    return Wrap(spacing: 6, runSpacing: 6, children: [
      for (var i = 0; i < spinLabels.length; i++)
        ChoiceChip(
          label: Text(spinLabels[i]),
          selected: value == i,
          onSelected: (_) => onChanged(i),
          selectedColor: dark ? ink : red,
          backgroundColor: Colors.white,
          labelStyle: TextStyle(color: value == i ? Colors.white : ink, fontWeight: FontWeight.w700),
          shape: const RoundedRectangleBorder(),
          showCheckmark: false,
        ),
    ]);
  }
}

class PhotoPage extends StatefulWidget {
  final OrbitLink link;
  final ui.Image picture;
  const PhotoPage({super.key, required this.link, required this.picture});

  @override
  State<PhotoPage> createState() => _PhotoPageState();
}

class _PhotoPageState extends State<PhotoPage> with SingleTickerProviderStateMixin {
  final _view = TransformationController();
  late final AnimationController _turn =
      AnimationController(vsync: this, duration: const Duration(seconds: 120))..repeat(); // 120 s = whole turns at 60, 20 and 8 s
  late int _spin = widget.link.status.spin;
  bool _preview = false; // show it turning, as on Orbit
  String? _problem;
  bool _done = false;
  double _side = 300; // size of the square on the screen

  @override
  void dispose() {
    _view.dispose();
    _turn.dispose();
    widget.picture.dispose();
    super.dispose();
  }

  /// The part inside the round window, as a photoSize x photoSize JPEG.
  Future<Uint8List> _cut() async {
    final rec = ui.PictureRecorder();
    final canvas = Canvas(rec);
    canvas.drawRect(const Rect.fromLTWH(0, 0, photoSize + 0.0, photoSize + 0.0), Paint()..color = Colors.black);
    canvas.scale(photoSize / _side);
    canvas.transform(_view.value.storage);
    paintImage(
      canvas: canvas,
      rect: Rect.fromLTWH(0, 0, _side, _side),
      image: widget.picture,
      fit: BoxFit.cover,
      filterQuality: FilterQuality.high,
    );
    final out = await rec.endRecording().toImage(photoSize, photoSize);
    final rgba = await out.toByteData(format: ui.ImageByteFormat.rawRgba);
    out.dispose();
    return compute(_encode, rgba!.buffer.asUint8List());
  }

  Future<void> _send() async {
    setState(() {
      _problem = null;
      _done = false;
    });
    final link = widget.link;
    try {
      final jpg = await _cut();
      await link.setSpin(_spin);
      final problem = await link.sendPhoto(jpg);
      if (!mounted) return;
      setState(() {
        _problem = problem;
        _done = problem == null;
      });
    } catch (e) {
      if (mounted) setState(() => _problem = 'Something went wrong with this photo. Try another one.');
    }
  }

  @override
  Widget build(BuildContext context) {
    final link = widget.link;
    return Scaffold(
      appBar: AppBar(
        backgroundColor: ink,
        foregroundColor: Colors.white,
        title: const Text('PHOTO FOR ORBIT', style: TextStyle(fontFamily: display, letterSpacing: 1)),
      ),
      body: SafeArea(
        child: ListenableBuilder(
          listenable: link,
          builder: (context, _) => ListView(
            padding: const EdgeInsets.fromLTRB(18, 12, 18, 30),
            children: [
              Text(_preview
                  ? 'This is how it turns on Orbit.'
                  : 'Move the photo with one finger, zoom with two. Orbit shows what is inside the circle.'),
              const SizedBox(height: 14),
              LayoutBuilder(builder: (context, c) {
                _side = c.maxWidth.clamp(200.0, 420.0);
                return Center(
                  child: SizedBox(
                    width: _side,
                    height: _side,
                    child: ClipRect(child: Stack(children: [
                      AnimatedBuilder(
                        animation: _turn,
                        builder: (context, child) {
                          final turns = !_preview || _spin == 0 || _spin == 4
                              ? 0.0
                              : _turn.value * (120 / [1, 60, 20, 8][_spin]);
                          return Transform.rotate(angle: turns * 6.2831853, child: child);
                        },
                        child: ClipRect(
                          child: InteractiveViewer(
                            transformationController: _view,
                            minScale: 1,
                            maxScale: 8,
                            panEnabled: !_preview,
                            scaleEnabled: !_preview,
                            child: SizedBox(
                              width: _side,
                              height: _side,
                              child: RawImage(image: widget.picture, fit: BoxFit.cover),
                            ),
                          ),
                        ),
                      ),
                      IgnorePointer(
                        child: CustomPaint(size: Size(_side, _side), painter: _RoundWindow(solid: _preview)),
                      ),
                    ])),
                  ),
                );
              }),
              const SizedBox(height: 8),
              Center(
                child: TextButton.icon(
                  onPressed: () => setState(() => _preview = !_preview),
                  icon: Icon(_preview ? Icons.crop : Icons.play_arrow, color: Colors.white),
                  label: Text(_preview ? 'Move the photo again' : 'Show it turning',
                      style: const TextStyle(color: Colors.white)),
                ),
              ),
              const SizedBox(height: 8),
              const Text('How it moves on Orbit', style: TextStyle(fontWeight: FontWeight.w700)),
              const SizedBox(height: 6),
              SpinChoice(value: _spin, onChanged: (i) => setState(() => _spin = i)),
              const SizedBox(height: 4),
              Text(
                switch (_spin) {
                  0 => 'The photo stays as it is.',
                  4 => 'The photo turns with gravity, so it stays upright however Orbit hangs.',
                  _ => 'One turn every ${[0, 60, 20, 8][_spin]} seconds.',
                },
                style: const TextStyle(color: Colors.white70),
              ),
              const SizedBox(height: 18),
              if (link.sendingPhoto) ...[
                const Text('Sending to Orbit...', style: TextStyle(fontWeight: FontWeight.w700)),
                const SizedBox(height: 8),
                LinearProgressIndicator(
                    value: link.photoProgress, minHeight: 10, color: red, backgroundColor: Colors.white24),
                const SizedBox(height: 8),
                const Text('Keep the phone close to Orbit.'),
              ] else if (_done) ...[
                const Text('Done! Look at Orbit.', style: TextStyle(fontFamily: display, fontSize: 26)),
                const SizedBox(height: 10),
                BigButton('BACK', onPressed: () => Navigator.of(context).pop()),
              ] else ...[
                if (_problem != null) ...[
                  Text(_problem!, style: const TextStyle(color: red, fontWeight: FontWeight.w700)),
                  const SizedBox(height: 10),
                ],
                if (link.state != LinkState.ready)
                  const Text('Orbit is not connected. Touch Orbit so it wakes up; the app finds it by itself.')
                else
                  BigButton(_problem == null ? 'SEND TO ORBIT' : 'TRY AGAIN', redButton: true, onPressed: _send),
              ],
            ],
          ),
        ),
      ),
    );
  }
}

/// Dims everything outside the circle and draws Orbit's red rim.
class _RoundWindow extends CustomPainter {
  final bool solid; // preview: the outside is black, as on Orbit's round screen
  _RoundWindow({required this.solid});

  @override
  void paint(Canvas canvas, Size size) {
    final r = Rect.fromLTWH(0, 0, size.width, size.height);
    final hole = Path()
      ..fillType = PathFillType.evenOdd
      ..addRect(r)
      ..addOval(r);
    canvas.drawPath(hole, Paint()..color = solid ? ink : const Color(0xB0000000));
    canvas.drawCircle(
      r.center,
      size.width / 2 - size.width * 2.5 / 466,
      Paint()
        ..style = PaintingStyle.stroke
        ..strokeWidth = size.width * 5 / 466
        ..color = red,
    );
  }

  @override
  bool shouldRepaint(_RoundWindow old) => old.solid != solid;
}

/// RGBA pixels -> JPEG Orbit can read (baseline). Runs off the main thread.
Uint8List _encode(Uint8List rgba) {
  final image = img.Image.fromBytes(
    width: photoSize,
    height: photoSize,
    bytes: rgba.buffer,
    numChannels: 4,
    order: img.ChannelOrder.rgba,
  );
  for (final q in [88, 75, 60]) {
    final jpg = img.encodeJpg(image, quality: q);
    if (jpg.length <= photoMaxBytes) return jpg;
  }
  return img.encodeJpg(image, quality: 45);
}

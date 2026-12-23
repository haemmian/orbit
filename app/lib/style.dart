import 'package:flutter/material.dart';

// Orbit's own look: red, black and white, slanted cards and loud letters.
const red = Color(0xFFE81020);
const darkRed = Color(0xFF69000C);
const ink = Color(0xFF000000);
const paper = Color(0xFFF5F4EE);
const display = 'Anton';

ThemeData orbitTheme() {
  final base = ThemeData(
    brightness: Brightness.dark,
    scaffoldBackgroundColor: ink,
    colorScheme: const ColorScheme.dark(primary: red, onPrimary: Colors.white, surface: ink),
    useMaterial3: true,
  );
  return base.copyWith(
    textTheme: base.textTheme.apply(bodyColor: paper, displayColor: paper),
    sliderTheme: const SliderThemeData(
      activeTrackColor: ink,
      inactiveTrackColor: Color(0x55000000),
      thumbColor: ink,
      overlayColor: Color(0x22000000),
      trackHeight: 6,
    ),
  );
}

/// "ORBIT" in cut-out letters, like the website header.
class Logo extends StatelessWidget {
  final double size;
  const Logo({super.key, this.size = 52});

  @override
  Widget build(BuildContext context) {
    const letters = 'ORBIT';
    final styles = [
      (paper, ink, 0.07),
      (red, Colors.white, -0.09),
      (ink, Colors.white, 0.04),
      (red, Colors.white, -0.06),
      (paper, ink, 0.08),
    ];
    return Transform.rotate(
      angle: -0.05,
      child: Row(
        mainAxisSize: MainAxisSize.min,
        children: [
          for (var i = 0; i < letters.length; i++)
            Transform.rotate(
              angle: styles[i].$3,
              child: Container(
                margin: const EdgeInsets.symmetric(horizontal: 2),
                padding: const EdgeInsets.symmetric(horizontal: 8),
                decoration: BoxDecoration(
                  color: styles[i].$1,
                  border: styles[i].$1 == ink ? Border.all(color: paper, width: 3) : null,
                ),
                child: Text(letters[i],
                    style: TextStyle(fontFamily: display, fontSize: size, height: 1.15, color: styles[i].$2)),
              ),
            ),
        ],
      ),
    );
  }
}

/// A slanted card with a hard shadow. [light] = white card, else red.
///
/// The slant is a fixed number of pixels, whatever the card's height, and the
/// content is padded by that much on both sides, so text and switches always
/// stay inside the card (tall cards, large system text, narrow phones).
class SlantCard extends StatelessWidget {
  final String title;
  final Widget child;
  final bool light;
  const SlantCard({super.key, required this.title, required this.child, this.light = false});

  static const slant = 12.0;

  @override
  Widget build(BuildContext context) {
    final fg = light ? ink : Colors.white;
    return Padding(
      padding: const EdgeInsets.only(bottom: 26, right: 8),
      child: CustomPaint(
        painter: _SlantPainter(fill: light ? paper : red, shadow: light ? red : darkRed),
        child: Padding(
          padding: const EdgeInsets.fromLTRB(18 + slant, 14, 18 + slant, 18),
          child: DefaultTextStyle.merge(
            style: TextStyle(color: fg, fontSize: 16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(title, style: TextStyle(fontFamily: display, fontSize: 24, letterSpacing: 1, color: fg)),
                const SizedBox(height: 8),
                child,
              ],
            ),
          ),
        ),
      ),
    );
  }
}

/// Parallelogram leaning right: the top edge starts [SlantCard.slant] in from
/// the left, the bottom edge ends that far in from the right.
class _SlantPainter extends CustomPainter {
  final Color fill, shadow;
  const _SlantPainter({required this.fill, required this.shadow});

  Path _shape(Size s, Offset o) {
    const k = SlantCard.slant;
    return Path()
      ..moveTo(o.dx + k, o.dy)
      ..lineTo(o.dx + s.width, o.dy)
      ..lineTo(o.dx + s.width - k, o.dy + s.height)
      ..lineTo(o.dx, o.dy + s.height)
      ..close();
  }

  @override
  void paint(Canvas canvas, Size size) {
    canvas.drawPath(_shape(size, const Offset(7, 8)), Paint()..color = shadow);
    canvas.drawPath(_shape(size, Offset.zero), Paint()..color = fill);
  }

  @override
  bool shouldRepaint(_SlantPainter old) => old.fill != fill || old.shadow != shadow;
}

/// A loud black (or red) button.
class BigButton extends StatelessWidget {
  final String label;
  final VoidCallback? onPressed;
  final bool redButton;
  const BigButton(this.label, {super.key, this.onPressed, this.redButton = false});

  @override
  Widget build(BuildContext context) {
    return Transform(
      transform: Matrix4.skewX(-0.12),
      child: FilledButton(
        onPressed: onPressed,
        style: FilledButton.styleFrom(
          backgroundColor: redButton ? red : ink,
          foregroundColor: Colors.white,
          disabledBackgroundColor: const Color(0xFF444444),
          shape: const RoundedRectangleBorder(),
          padding: const EdgeInsets.symmetric(horizontal: 22, vertical: 16),
        ),
        child: Text(label, style: const TextStyle(fontFamily: display, fontSize: 20, letterSpacing: 1)),
      ),
    );
  }
}

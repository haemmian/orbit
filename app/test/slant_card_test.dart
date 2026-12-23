import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:orbit_app/style.dart';

// Tall cards used to cut their content with the slanted right edge, because the
// slant grew with the card's height. Now the slant is fixed and the content is
// padded by it: check that on a narrow phone with large text.
void main() {
  for (final scale in [1.0, 1.6, 2.2]) {
    testWidgets('tall card keeps its content inside (text x$scale, 320 px wide)', (tester) async {
      tester.view.physicalSize = const Size(320, 2400);
      tester.view.devicePixelRatio = 1;
      addTearDown(tester.view.reset);
      const switchKey = Key('switch');
      await tester.pumpWidget(MaterialApp(
        home: MediaQuery(
          data: MediaQueryData(size: const Size(320, 2400), textScaler: TextScaler.linear(scale)),
          child: Scaffold(
            body: ListView(padding: const EdgeInsets.all(18), children: [
              SlantCard(
                title: 'HOW TO PLAY',
                light: true,
                child: Column(children: [
                  for (var i = 0; i < 12; i++)
                    const Text('Watch: swipe left on the cat to see the clock and the date, '
                        'charge it with the USB-C cable when it looks tired.'),
                  SwitchListTile(key: switchKey, value: true, onChanged: (_) {}, title: const Text('React to sounds')),
                ]),
              ),
            ]),
          ),
        ),
      ));
      expect(tester.takeException(), isNull);
      final card = tester.getRect(find.byType(SlantCard));
      final sw = tester.getRect(find.byKey(switchKey));
      // The card's right edge at the bottom is (card width - 8 shadow gap - slant).
      final rightAtBottom = card.right - 8 - SlantCard.slant;
      final leftAtTop = card.left + SlantCard.slant;
      expect(sw.right, lessThanOrEqualTo(rightAtBottom));
      final texts = find.byType(Text);
      for (var i = 0; i < texts.evaluate().length; i++) {
        final r = tester.getRect(texts.at(i));
        expect(r.right, lessThanOrEqualTo(rightAtBottom), reason: 'text past the right edge');
        expect(r.left, greaterThanOrEqualTo(leftAtTop), reason: 'text past the left edge');
      }
    });
  }
}

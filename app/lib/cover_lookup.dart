import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import 'package:image/image.dart' as img;

import 'protocol.dart';

/// Finds a song's cover online, for iPhones: Apple Media Service tells Orbit
/// the title and artist but not the cover. Only the title and artist go to
/// Apple's public iTunes Search API (no account, no key). Returns a
/// [coverSize] x [coverSize] JPEG for Orbit, or null when nothing fits.
class CoverLookup {
  final Map<String, Uint8List?> _cache = {};

  Future<Uint8List?> find(String title, String artist) async {
    final id = '${artist.toLowerCase()}|${title.toLowerCase()}';
    if (_cache.containsKey(id)) return _cache[id];
    Uint8List? jpg;
    try {
      jpg = await _find(title, artist);
    } catch (_) {
      jpg = null; // offline, or a picture we can't read: Orbit keeps its note
    }
    if (_cache.length > 50) _cache.clear();
    _cache[id] = jpg;
    return jpg;
  }

  Future<Uint8List?> _find(String title, String artist) async {
    final term = '$artist $title'.trim();
    if (term.isEmpty) return null;
    final uri = Uri.https('itunes.apple.com', '/search',
        {'term': term, 'media': 'music', 'entity': 'song', 'limit': '10'});
    final body = await _get(uri);
    if (body == null) return null;
    final results = (jsonDecode(utf8.decode(body)) as Map<String, dynamic>)['results'] as List? ?? [];
    if (results.isEmpty) return null;

    // The best match: same title (ignoring "(Remastered)" etc.) and artist, else the first hit.
    String norm(String s) => s.toLowerCase().replaceAll(RegExp(r'\(.*?\)|\[.*?\]'), '').replaceAll(RegExp(r'[^a-z0-9]'), '');
    final t = norm(title), a = norm(artist);
    Map<String, dynamic>? best;
    for (final r in results.cast<Map<String, dynamic>>()) {
      final rt = norm('${r['trackName'] ?? ''}'), ra = norm('${r['artistName'] ?? ''}');
      if (rt == t && (a.isEmpty || ra.contains(a) || a.contains(ra))) {
        best = r;
        break;
      }
      if (best == null && (rt.contains(t) || t.contains(rt)) && (a.isEmpty || ra.contains(a) || a.contains(ra))) best = r;
    }
    best ??= results.first as Map<String, dynamic>;
    final small = best['artworkUrl100'] as String?;
    if (small == null) return null;
    // Apple serves any size by changing the number in the address
    final big = small.replaceFirst(RegExp(r'\d+x\d+bb'), '600x600bb');
    final pic = await _get(Uri.parse(big));
    if (pic == null) return null;
    final decoded = img.decodeImage(pic);
    if (decoded == null) return null;
    final square = img.copyResizeCropSquare(decoded, size: coverSize, interpolation: img.Interpolation.average);
    for (final q in [75, 60, 45]) {
      final out = img.encodeJpg(square, quality: q); // baseline JPEG, which Orbit can read
      if (out.length <= coverMaxBytes) return out;
    }
    return null;
  }

  Future<Uint8List?> _get(Uri uri) async {
    final c = HttpClient()..connectionTimeout = const Duration(seconds: 8);
    try {
      final req = await c.getUrl(uri);
      final res = await req.close().timeout(const Duration(seconds: 10));
      if (res.statusCode != 200) return null;
      final b = BytesBuilder(copy: false);
      await for (final chunk in res.timeout(const Duration(seconds: 15))) {
        b.add(chunk);
      }
      return b.takeBytes();
    } finally {
      c.close();
    }
  }
}

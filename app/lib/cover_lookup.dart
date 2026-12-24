import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import 'package:image/image.dart' as img;

import 'protocol.dart';

/// Finds a song's cover online, for iPhones: Apple Media Service tells Orbit
/// the title and artist but not the cover. Only the title and artist go to
/// Apple's public iTunes Search API (no account, no key). Returns a
/// [coverSize] x [coverSize] JPEG for Orbit, or null when nothing fits.
/// Throws when offline or the server fails (not remembered, so it can try again).
class CoverLookup {
  final Map<String, Uint8List?> _cache = {};

  Future<Uint8List?> find(String title, String artist) async {
    final id = '${artist.toLowerCase()}|${title.toLowerCase()}';
    if (_cache.containsKey(id)) return _cache[id];
    final jpg = await _find(title, artist);
    if (_cache.length > 50) _cache.clear();
    _cache[id] = jpg;
    return jpg;
  }

  // YouTube Music titles and artists often carry extras the music store
  // doesn't: "(Official Video)", "[Lyrics]", "feat. X", "Artist - Topic",
  // "ArtistVEVO", or "Artist - Song" as the title of a video.
  static String cleanTitle(String t) => t
      .replaceAll(RegExp(r'\s*[\(\[][^\)\]]*[\)\]]'), '')
      .replaceAll(RegExp(r'\s+(feat\.?|ft\.?|featuring)\s.*$', caseSensitive: false), '')
      .replaceAll(RegExp(r'\s*\|.*$'), '')
      .trim();
  static String cleanArtist(String a) => a
      .replaceAll(RegExp(r'\s*-\s*Topic$', caseSensitive: false), '')
      .replaceAll(RegExp(r'VEVO$'), '')
      .replaceAll(RegExp(r'\s*(,|&| x | feat\.?| ft\.?).*$', caseSensitive: false), '')
      .trim();
  static String norm(String s) =>
      s.toLowerCase().replaceAll(RegExp(r'\(.*?\)|\[.*?\]'), '').replaceAll(RegExp(r'[^a-z0-9]'), '');

  Future<Uint8List?> _find(String title, String artist) async {
    final t = cleanTitle(title), a = cleanArtist(artist);
    // "Artist - Song" as the title (a music video): split it
    final dash = t.indexOf(' - ');
    final tries = <(String, String)>[(a, t)];
    if (dash > 0) tries.add((t.substring(0, dash).trim(), t.substring(dash + 3).trim()));
    tries.add(('', t)); // the title alone
    Map<String, dynamic>? best;
    for (final (qa, qt) in tries) {
      if (qt.isEmpty) continue;
      best = await _search(qa, qt);
      if (best != null) break;
    }
    if (best == null) return null;
    final small = best['artworkUrl100'] as String?;
    if (small == null) return null;
    // Apple serves any size by changing the number in the address
    final big = small.replaceFirst(RegExp(r'\d+x\d+bb'), '600x600bb');
    final pic = await _get(Uri.parse(big));
    final decoded = img.decodeImage(pic);
    if (decoded == null) return null;
    final square = img.copyResizeCropSquare(decoded, size: coverSize, interpolation: img.Interpolation.average);
    for (final q in [75, 60, 45]) {
      final out = img.encodeJpg(square, quality: q); // baseline JPEG, which Orbit can read
      if (out.length <= coverMaxBytes) return out;
    }
    return null;
  }

  /// The store's best match for [title] by [artist] ('' = any), or null.
  Future<Map<String, dynamic>?> _search(String artist, String title) async {
    final uri = Uri.https('itunes.apple.com', '/search',
        {'term': '$artist $title'.trim(), 'media': 'music', 'entity': 'song', 'limit': '15'});
    final body = await _get(uri);
    final results = ((jsonDecode(utf8.decode(body)) as Map<String, dynamic>)['results'] as List? ?? [])
        .cast<Map<String, dynamic>>();
    final t = norm(title), a = norm(artist);
    if (t.isEmpty) return null;
    bool artistOk(Map<String, dynamic> r) {
      if (a.isEmpty) return true;
      final ra = norm('${r['artistName'] ?? ''}');
      return ra.contains(a) || a.contains(ra);
    }
    // Same title first, then a title that contains it (or the other way round)
    for (final r in results) {
      if (norm('${r['trackName'] ?? ''}') == t && artistOk(r)) return r;
    }
    for (final r in results) {
      final rt = norm('${r['trackName'] ?? ''}');
      if (rt.isNotEmpty && (rt.contains(t) || t.contains(rt)) && artistOk(r)) return r;
    }
    return null; // nothing that fits: better the note than a wrong cover
  }

  Future<Uint8List> _get(Uri uri) async {
    final c = HttpClient()..connectionTimeout = const Duration(seconds: 8);
    try {
      final req = await c.getUrl(uri);
      final res = await req.close().timeout(const Duration(seconds: 10));
      if (res.statusCode != 200) throw HttpException('HTTP ${res.statusCode}', uri: uri);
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

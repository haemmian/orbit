// music_ui.h - the music screen: the song's cover, title and artist, and
// back / play-pause / skip buttons. Same red, black and white look as ui.h.
// With a cover, the cover fills the whole round screen (drawn like a photo,
// photo_ui.h) and the title and buttons sit see-through on a dark fade at the
// bottom, so they read on light and dark covers alike. Without one: a note on a
// red card.
//
// Pure C++ like face.h and ui.h, so tools/preview_cat.cpp can render it on a PC.
#pragma once
#include "ui.h"
#include "photo_ui.h"
#include <algorithm>
#include <cstring>
#include <cstdlib>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif   // drawPhoto: the full-screen cover uses the same fast path

namespace cat {

constexpr int ART_N = 200;                       // card size when there is no cover
constexpr int COVER_N = PHOTO_N;                 // the phone sends covers as 464 x 464 JPEGs
constexpr float ART_CY = 150;                    // cover centre
constexpr float MUSIC_TITLE_Y = 268, MUSIC_ARTIST_Y = 302;
constexpr float MUSIC_COVER_TITLE_Y = 284;
// How long a song stays on screen before it goes dark (COMMAND musicshow=0..3)
static const uint16_t MUSIC_SHOW_OPTIONS[4] = {30, 60, 120, 300};   // seconds; default 1 = 1 min          // title over a full-screen cover
constexpr float MUSIC_BTN_Y = 386, MUSIC_BTN_DX = 104, MUSIC_PLAY_R = 42, MUSIC_SIDE_R = 32;

struct MusicView {
  const char* title = "";
  const char* artist = "";
  bool playing = false;
  const uint16_t* art = nullptr;   // COVER_N x COVER_N RGB565, or nullptr (a note is drawn)
  bool linked = true;              // a phone is connected (buttons work)
  int pressed = -1;                // 0 back, 1 play/pause, 2 skip
  uint32_t artKey = 0;             // changes when a new cover lands in the same buffer
  float buttons = 1.f;             // 0..1: the buttons fade out a while after the last tap
  bool turning = false;            // the cover moves (setting other than "still")
  float angle = 0;                 // the cover's turn, radians
};

// The music page without its buttons, kept from the last time it was drawn:
// cover, dark fade and text take ~150 ms to draw, a copy takes a few ms. So
// the buttons can fade smoothly and a press redraws fast. Screen rows, 466 x 466.
struct MusicBack {
  uint16_t* px = nullptr;
  uint32_t key = 0;                // what the copy shows (0 = nothing)
  uint32_t fill = 0;               // key the rows below are being filled for
  uint8_t rowOk[N] = {};           // rows already copied for `fill`
  int rowsOk = 0;
};
inline MusicBack musicBack;

inline uint32_t fnv(uint32_t h, const char* s) {
  for (; s && *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
  return h;
}
inline uint32_t musicBackKey(const MusicView& m, int rot) {
  uint32_t h = 2166136261u;
  h = fnv(h, m.title);
  h = (h ^ 0x1f) * 16777619u;
  h = fnv(h, m.artist);
  h = (h ^ (m.art ? m.artKey * 2654435761u + 1 : 7)) * 16777619u;
  h = (h ^ (uint32_t)(m.linked * 2 + (rot & 3) * 4)) * 16777619u;
  return h ? h : 1;
}

inline uint16_t* musicBackAlloc() {
#ifdef ESP_PLATFORM
  return (uint16_t*)heap_caps_malloc(N * N * 2, MALLOC_CAP_SPIRAM);   // 424 KB in PSRAM
#else
  return (uint16_t*)malloc(N * N * 2);
#endif
}

// 0 = back, 1 = play/pause, 2 = skip, -1 = none
inline int musicHit(float x, float y) {
  if (fabsf(y - MUSIC_BTN_Y) > 52) return -1;
  for (int i = 0; i < 3; i++)
    if (fabsf(x - (CX + (i - 1) * MUSIC_BTN_DX)) < 50) return i;
  return -1;
}

// Text that fits in maxW pixels; long text ends in "..."
inline void fitText(const Font& f, const char* in, char* out, int outLen, int maxW) {
  strncpy(out, in, outLen - 1);
  out[outLen - 1] = 0;
  if (textWidth(f, out) <= maxW) return;
  const int dots = textWidth(f, "...");
  int n = (int)strlen(out);
  while (n > 0) {
    out[--n] = 0;
    if (textWidth(f, out) + dots <= maxW) break;
  }
  while (n > 0 && out[n - 1] == ' ') out[--n] = 0;
  if (n + 4 <= outLen) strcat(out, "...");
}

template <class G>
void iconNote(Pen<G>& p, float x, float y, float s, uint16_t c) {
  // two eighth notes joined by a beam
  p.ellipse(x - s * 0.55f, y + s * 0.62f, s * 0.36f, s * 0.27f, c);
  p.ellipse(x + s * 0.55f, y + s * 0.48f, s * 0.36f, s * 0.27f, c);
  p.line(x - s * 0.24f, y + s * 0.6f, x - s * 0.24f, y - s * 0.62f, s * 0.15f, c);
  p.line(x + s * 0.86f, y + s * 0.46f, x + s * 0.86f, y - s * 0.76f, s * 0.15f, c);
  p.quad(x - s * 0.31f, y - s * 0.62f, x + s * 0.93f, y - s * 0.98f, x + s * 0.93f, y - s * 0.66f,
         x - s * 0.31f, y - s * 0.30f, c);
}

template <class G>
void iconSkip(Pen<G>& p, float x, float y, float s, int dir, uint16_t c) {   // dir +1 skip, -1 back
  p.tri(x - dir * s * 0.75f, y - s * 0.6f, x - dir * s * 0.75f, y + s * 0.6f, x + dir * s * 0.15f, y, c);
  p.tri(x - dir * s * 0.1f, y - s * 0.6f, x - dir * s * 0.1f, y + s * 0.6f, x + dir * s * 0.8f, y, c);
  p.line(x + dir * s * 0.85f, y - s * 0.6f, x + dir * s * 0.85f, y + s * 0.6f, s * 0.2f, c);
}

// Darken the screen towards black, more towards the bottom: a = how much
// (0..1) at face row yA, rising to b at row yB, then staying at b.
template <class G>
void fadeDown(Pen<G>& p, float yA, float yB, float a, float b) {
  for (int py = p.y0; py < p.y1; py++) {
    uint16_t* row = p.row(py);
    for (int px = 0; px < N; px++) {
      float x, y;
      screenToFacePx(p.rot, (float)px, (float)py, x, y);
      if (y < yA) { if (p.rot == 0) break; continue; }
      const float t = y >= yB ? 1.f : (y - yA) / (yB - yA);
      const int keep = (int)((1.f - (a + (b - a) * t)) * 32.f + 0.5f);   // 0..32
      const uint16_t d = row[px];
      row[px] = (uint16_t)((((d >> 11) * keep >> 5) << 11) | (((((d >> 5) & 63) * keep) >> 5) << 5) |
                           ((d & 31) * keep >> 5));
    }
  }
}

// A disc mixed over what is behind it (alpha 0..1), anti-aliased at the edge.
template <class G>
void circleAlpha(Pen<G>& p, float cx, float cy, float r, uint16_t c, float alpha) {
  float sx, sy;
  p.map(cx, cy, sx, sy);
  for (int py = p.top(sy - r - 1); py <= p.bottom(sy + r + 1); py++) {
    uint16_t* row = p.row(py);
    for (int px = Pen<G>::clampX(sx - r - 1); px <= Pen<G>::clampX(sx + r + 1); px++) {
      const float d = sqrtf((px + 0.5f - sx) * (px + 0.5f - sx) + (py + 0.5f - sy) * (py + 0.5f - sy));
      const float cov = fminf(1.f, fmaxf(0.f, r - d + 0.5f));
      if (cov > 0) Pen<G>::mix(row[px], c, cov * alpha);
    }
  }
}

// Text with a soft dark shadow, so it reads on any picture.
template <class G>
void shadowText(Pen<G>& p, const Font& f, const char* s, float x, float y, uint16_t c, uint16_t sh) {
  drawText(p, f, s, x + 2, y + 2, sh);
  drawText(p, f, s, x, y, c);
}

template <class G>
void drawMusicButtons(Pen<G>& p, const Colors& k, const MusicView& m, bool overCover) {
  for (int i = 0; i < 3; i++) {
    const float x = CX + (i - 1) * MUSIC_BTN_DX, y = MUSIC_BTN_Y;
    const bool hot = m.pressed == i;
    const float r = i == 1 ? MUSIC_PLAY_R : MUSIC_SIDE_R;
    const uint16_t ink = hot ? k.red : k.white;
    if (overCover) {
      // see-through: the cover shows a little through the buttons
      if (hot) p.circle(x, y, r, k.white);
      else if (!m.linked) circleAlpha(p, x, y, r, k.bg, 0.55f);
      else if (i == 1) circleAlpha(p, x, y, r, k.red, 0.78f);
      else { circleAlpha(p, x, y, r + 3, k.white, 0.55f); circleAlpha(p, x, y, r, k.bg, 0.55f); }
    } else {
      uint16_t disc = !m.linked ? k.darkRed : hot ? k.white : (i == 1 ? k.red : k.bg);
      if (i != 1 && !hot && m.linked) p.circle(x, y, r + 3, k.whisker);   // thin ring
      p.circle(x, y, r, disc);
    }
    if (i == 1) {
      if (m.playing) {
        p.line(x - 10, y - 15, x - 10, y + 15, 10, ink);
        p.line(x + 10, y - 15, x + 10, y + 15, 10, ink);
      } else {
        p.tri(x - 11, y - 18, x - 11, y + 18, x + 19, y, ink);
      }
    } else {
      iconSkip(p, x, y, 15, i == 0 ? -1 : 1, ink);
    }
  }
}

// Title, artist (and "connecting...") over a cover.
template <class G>
void drawCoverText(Pen<G>& p, const Colors& k, const MusicView& m) {
  char buf[96];
  fitText(LABEL, m.title && *m.title ? m.title : "Music", buf, sizeof buf, 320);
  shadowText(p, LABEL, buf, CX, MUSIC_COVER_TITLE_Y, k.white, k.bg);
  fitText(LABEL, m.artist ? m.artist : "", buf, sizeof buf, 290);
  shadowText(p, LABEL, buf, CX, MUSIC_COVER_TITLE_Y + 33, rgb(215, 214, 208), k.bg);
  if (!m.linked) shadowText(p, LABEL, "connecting...", CX, 14, k.white, k.bg);
}

// ---- A turning cover: the cover moves, title and buttons stay put ----------
// Drawing the text and buttons every frame would be slow, so they are drawn
// once into a layer (colour + coverage per pixel, found by drawing them over
// black and over white), and each frame only mixes that layer over the
// turned cover. The dark fade is a table per face row.
struct MusicLayer {
  uint16_t* col = nullptr;         // N x N, colour where a > 0
  uint8_t* a = nullptr;            // N x N, coverage 0..255
  int16_t x0[N], x1[N];            // per screen row: first..last covered pixel (x1 < x0: none)
  uint32_t key = 0;
  int8_t keepRot = -1;
  uint8_t keep[N];                 // fade: how much of the cover stays (0..32), by face row
};
inline MusicLayer musicLayer;

inline uint32_t musicLayerKey(const MusicView& m, int rot) {
  uint32_t h = musicBackKey(m, rot);
  h = (h ^ (uint32_t)(m.playing * 8 + (m.pressed + 1))) * 16777619u;
  return h ? h : 1;
}

template <class G>
void buildMusicLayer(const Pen<G>& like, const Colors& k, const MusicView& m) {
  MusicLayer& L = musicLayer;
  constexpr int ROWS = 34;
  static uint16_t* black = nullptr;
  static uint16_t* white = nullptr;
  if (!L.col) {
#ifdef ESP_PLATFORM
    L.col = (uint16_t*)heap_caps_malloc(N * N * 2, MALLOC_CAP_SPIRAM);
    L.a = (uint8_t*)heap_caps_malloc(N * N, MALLOC_CAP_SPIRAM);
    black = (uint16_t*)heap_caps_malloc(N * ROWS * 2, MALLOC_CAP_SPIRAM);
    white = (uint16_t*)heap_caps_malloc(N * ROWS * 2, MALLOC_CAP_SPIRAM);
#else
    L.col = (uint16_t*)malloc(N * N * 2);
    L.a = (uint8_t*)malloc(N * N);
    black = (uint16_t*)malloc(N * ROWS * 2);
    white = (uint16_t*)malloc(N * ROWS * 2);
#endif
  }
  if (!L.col || !L.a || !black || !white) return;
  MusicView full = m;
  full.buttons = 1.f;
  for (int y = 0; y < N; y += ROWS) {
    const int rows = std::min(ROWS, N - y);
    G gb{black}, gw{white};
    Pen<G> pb{&gb, like.rot, y, y + rows}, pw{&gw, like.rot, y, y + rows};
    std::fill(black, black + N * rows, (uint16_t)0x0000);
    std::fill(white, white + N * rows, (uint16_t)0xFFFF);
    drawCoverText(pb, k, full); drawMusicButtons(pb, k, full, true);
    drawCoverText(pw, k, full); drawMusicButtons(pw, k, full, true);
    for (int r = 0; r < rows; r++) {
      const int sy = y + r;
      int16_t first = N, last = -1;
      for (int x = 0; x < N; x++) {
        const uint16_t B = black[r * N + x], W = white[r * N + x];
        // over black: c*a; over white: c*a + (1-a)  =>  1-a = W - B
        const int br = B >> 11, bg = (B >> 5) & 63, bb = B & 31;
        const int wr = W >> 11, wg = (W >> 5) & 63, wb = W & 31;
        const int gone = ((wr - br) * 255 / 31 + (wg - bg) * 255 / 63 + (wb - bb) * 255 / 31) / 3;   // (1-a)*255
        const int a = std::max(0, std::min(255, 255 - gone));
        L.a[sy * N + x] = (uint8_t)a;
        if (a < 8) { L.a[sy * N + x] = 0; continue; }
        // colour = (over black) / a
        const int cr = std::min(31, br * 255 / a), cg = std::min(63, bg * 255 / a), cb = std::min(31, bb * 255 / a);
        L.col[sy * N + x] = (uint16_t)(cr << 11 | cg << 5 | cb);
        if (first == N) first = x;
        last = x;
      }
      L.x0[sy] = first; L.x1[sy] = last;
    }
  }
}

template <class G>
void drawMusicTurning(Pen<G>& p, const Colors& k, const MusicView& m) {
  MusicLayer& L = musicLayer;
  PhotoView v;
  v.img = m.art;
  v.angle = m.angle;
  drawPhoto(p, k, v);
  // Dark fade towards the bottom (as fadeDown, from a table)
  if (L.keepRot != p.rot) {
    for (int y = 0; y < N; y++) {
      const float t = y < 190 ? 0.f : y >= 300 ? 1.f : (y - 190) / 110.f;
      L.keep[y] = (uint8_t)((1.f - 0.72f * t) * 32.f + 0.5f);
    }
    L.keepRot = (int8_t)p.rot;
  }
  const uint32_t key = musicLayerKey(m, p.rot);
  if (L.key != key) { buildMusicLayer(p, k, m); L.key = L.col ? key : 0; }
  // Where the buttons are (screen rectangle), so they can fade on their own
  int bx0 = N, bx1 = -1, by0 = N, by1 = -1;
  for (int i = 0; i < 2; i++)
    for (int j = 0; j < 2; j++) {
      float sx, sy;
      p.map(CX + (i ? 1 : -1) * (MUSIC_BTN_DX + 50), MUSIC_BTN_Y + (j ? 1 : -1) * 47, sx, sy);
      bx0 = std::min(bx0, (int)sx); bx1 = std::max(bx1, (int)sx + 1);
      by0 = std::min(by0, (int)sy); by1 = std::max(by1, (int)sy + 1);
    }
  const int btnA = (int)(std::max(0.f, std::min(1.f, m.buttons)) * 32.f + 0.5f);
  for (int py = p.y0; py < p.y1; py++) {
    uint16_t* row = p.row(py);
    // fade: face row of screen pixel (px, py) is fy0 + px * fdx
    float fx, fyA, fyB;
    screenToFacePx(p.rot, 0.f, (float)py, fx, fyA);
    screenToFacePx(p.rot, 1.f, (float)py, fx, fyB);
    const int fy0 = (int)(fyA + 0.5f), fdx = (int)(fyB - fyA + (fyB >= fyA ? 0.5f : -0.5f));
    if (fdx == 0) {
      const int keep = L.keep[std::max(0, std::min(N - 1, fy0))];
      if (keep < 32)
        for (int x = 0; x < N; x++) {
          const uint16_t d = row[x];
          row[x] = (uint16_t)((((d >> 11) * keep >> 5) << 11) | (((((d >> 5) & 63) * keep) >> 5) << 5) | ((d & 31) * keep >> 5));
        }
    } else {
      for (int x = 0; x < N; x++) {
        const int keep = L.keep[std::max(0, std::min(N - 1, fy0 + x * fdx))];
        const uint16_t d = row[x];
        row[x] = (uint16_t)((((d >> 11) * keep >> 5) << 11) | (((((d >> 5) & 63) * keep) >> 5) << 5) | ((d & 31) * keep >> 5));
      }
    }
    if (!L.key || L.x1[py] < L.x0[py]) continue;
    // The text and buttons layer on top
    const uint8_t* a = L.a + py * N;
    const uint16_t* c = L.col + py * N;
    const bool inBtnRows = py >= by0 && py <= by1;
    for (int x = L.x0[py]; x <= L.x1[py]; x++) {
      int al = a[x];
      if (!al) continue;
      int a32 = (al * 32 + 128) >> 8;
      if (inBtnRows && x >= bx0 && x <= bx1) a32 = (a32 * btnA) >> 5;
      if (!a32) continue;
      const uint16_t d = row[x], s = c[x];
      int r = d >> 11, g = (d >> 5) & 63, b = d & 31;
      r += (((s >> 11) - r) * a32) >> 5;
      g += ((((s >> 5) & 63) - g) * a32) >> 5;
      b += (((s & 31) - b) * a32) >> 5;
      row[x] = (uint16_t)(r << 11 | g << 5 | b);
    }
  }
}

template <class G>
void drawMusicBack(Pen<G>& p, const Colors& k, const MusicView& m) {
  char buf[96];
  if (m.art) {
    // Cover over the whole screen, a dark fade behind the text and buttons
    PhotoView v;
    v.img = m.art;
    drawPhoto(p, k, v);
    fadeDown(p, 190, 300, 0.f, 0.72f);
    drawCoverText(p, k, m);
    return;
  }

  // No cover: a note on a tilted red card with a dark shadow
  const float half = ART_N / 2.f;
  card(p, CX + 9, ART_CY + 10, ART_N + 22, ART_N + 22, -0.07f, k.darkRed);
  card(p, CX, ART_CY, ART_N + 22, ART_N + 22, -0.07f, k.red);
  p.quad(CX - half, ART_CY - half, CX + half, ART_CY - half, CX + half, ART_CY + half,
         CX - half, ART_CY + half, k.bg);
  iconNote(p, CX - 6, ART_CY - 6, 62, k.white);

  fitText(LABEL, m.title && *m.title ? m.title : "Music", buf, sizeof buf, 330);
  drawText(p, LABEL, buf, CX, MUSIC_TITLE_Y, k.white);
  fitText(LABEL, m.artist ? m.artist : "", buf, sizeof buf, 300);
  drawText(p, LABEL, buf, CX, MUSIC_ARTIST_Y, k.whisker);
  if (!m.linked) drawText(p, LABEL, "connecting...", CX, 10, k.whisker);
}

// The music page: the background from the kept copy when it still shows the
// same thing, then the buttons, mixed in by m.buttons (0 = gone, 1 = solid).
template <class G>
void drawMusic(Pen<G>& p, const Colors& k, const MusicView& m) {
  if (m.art && m.turning) { drawMusicTurning(p, k, m); return; }
  MusicBack& b = musicBack;
  if (!b.px) b.px = musicBackAlloc();
  const uint32_t key = musicBackKey(m, p.rot);
  if (b.px && b.key == key) {
    for (int y = p.y0; y < p.y1; y++) memcpy(p.row(y), b.px + y * N, N * 2);
  } else {
    drawMusicBack(p, k, m);
    if (b.px) {
      if (b.fill != key) { b.fill = key; b.key = 0; memset(b.rowOk, 0, sizeof b.rowOk); b.rowsOk = 0; }
      for (int y = p.y0; y < p.y1; y++)
        if (!b.rowOk[y]) { memcpy(b.px + y * N, p.row(y), N * 2); b.rowOk[y] = 1; b.rowsOk++; }
      if (b.rowsOk >= N) b.key = key;
    }
  }
  const float a = m.buttons;
  if (a <= 0.02f) return;
  const bool over = m.art != nullptr;
  if (a >= 0.98f || !b.px) { if (a >= 0.5f) drawMusicButtons(p, k, m, over); return; }
  drawMusicButtons(p, k, m, over);
  // Fading: mix each button pixel back towards the page behind it.
  int x0 = N, x1 = 0, y0 = N, y1 = 0;
  for (int i = 0; i < 2; i++)
    for (int j = 0; j < 2; j++) {
      float sx, sy;
      p.map(CX + (i ? 1 : -1) * (MUSIC_BTN_DX + 50), MUSIC_BTN_Y + (j ? 1 : -1) * 47, sx, sy);
      x0 = std::min(x0, (int)sx); x1 = std::max(x1, (int)sx + 1); y0 = std::min(y0, (int)sy); y1 = std::max(y1, (int)sy + 1);
    }
  x0 = std::max(x0, 0); x1 = std::min(x1, N - 1); y0 = std::max(y0, p.y0); y1 = std::min(y1, p.y1 - 1);
  for (int y = y0; y <= y1; y++) {
    uint16_t* row = p.row(y);
    const uint16_t* back = b.px + y * N;
    for (int x = x0; x <= x1; x++) {
      if (row[x] == back[x]) continue;
      uint16_t d = back[x];
      Pen<G>::mix(d, row[x], a);
      row[x] = d;
    }
  }
}

}  // namespace cat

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
#include "photo_ui.h"   // drawPhoto: the full-screen cover uses the same fast path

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
};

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

template <class G>
void drawMusic(Pen<G>& p, const Colors& k, const MusicView& m) {
  char buf[96];
  if (m.art) {
    // Cover over the whole screen, a dark fade behind the text and buttons
    PhotoView v;
    v.img = m.art;
    drawPhoto(p, k, v);
    fadeDown(p, 190, 300, 0.f, 0.72f);
    fitText(LABEL, m.title && *m.title ? m.title : "Music", buf, sizeof buf, 320);
    shadowText(p, LABEL, buf, CX, MUSIC_COVER_TITLE_Y, k.white, k.bg);
    fitText(LABEL, m.artist ? m.artist : "", buf, sizeof buf, 290);
    shadowText(p, LABEL, buf, CX, MUSIC_COVER_TITLE_Y + 33, rgb(215, 214, 208), k.bg);
    drawMusicButtons(p, k, m, true);
    if (!m.linked) shadowText(p, LABEL, "connecting...", CX, 14, k.white, k.bg);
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
  drawMusicButtons(p, k, m, false);
  if (!m.linked) drawText(p, LABEL, "connecting...", CX, 10, k.whisker);
}

}  // namespace cat

// music_ui.h - the music screen: the song's cover, title and artist, and
// back / play-pause / skip buttons. Same red, black and white look as ui.h.
//
// Pure C++ like face.h and ui.h, so tools/preview_cat.cpp can render it on a PC.
#pragma once
#include "ui.h"

namespace cat {

constexpr int ART_N = 200;                       // cover size in pixels (the phone sends 200 x 200)
constexpr float ART_CY = 150;                    // cover centre
constexpr float MUSIC_TITLE_Y = 268, MUSIC_ARTIST_Y = 302;
constexpr float MUSIC_BTN_Y = 386, MUSIC_BTN_DX = 104, MUSIC_PLAY_R = 42, MUSIC_SIDE_R = 32;

struct MusicView {
  const char* title = "";
  const char* artist = "";
  bool playing = false;
  const uint16_t* art = nullptr;   // ART_N x ART_N RGB565, or nullptr (a note is drawn)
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

// An ART_N x ART_N picture with its top-left corner at (x0, y0), copied
// straight into the strip (works for every FACE_ROTATION).
template <class G>
void drawImage(Pen<G>& p, const uint16_t* img, int x0, int y0) {
  for (int py = p.y0; py < p.y1; py++) {
    uint16_t* row = p.row(py);
    for (int px = 0; px < N; px++) {
      int x, y;   // screen pixel -> face pixel (the inverse of Pen::map)
      switch (p.rot & 3) {
        case 0: x = px;         y = py;         break;
        case 1: x = py;         y = N - 1 - px; break;
        case 2: x = N - 1 - px; y = N - 1 - py; break;
        default: x = N - 1 - py; y = px;        break;
      }
      x -= x0; y -= y0;
      if ((unsigned)x < (unsigned)ART_N && (unsigned)y < (unsigned)ART_N) row[px] = img[y * ART_N + x];
    }
  }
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

template <class G>
void drawMusic(Pen<G>& p, const Colors& k, const MusicView& m) {
  // Cover on a tilted red card with a dark shadow
  const float half = ART_N / 2.f;
  card(p, CX + 9, ART_CY + 10, ART_N + 22, ART_N + 22, -0.07f, k.darkRed);
  card(p, CX, ART_CY, ART_N + 22, ART_N + 22, -0.07f, k.red);
  if (m.art) {
    drawImage(p, m.art, (int)(CX - half), (int)(ART_CY - half));
  } else {
    p.quad(CX - half, ART_CY - half, CX + half, ART_CY - half, CX + half, ART_CY + half,
           CX - half, ART_CY + half, k.bg);
    iconNote(p, CX - 6, ART_CY - 6, 62, k.white);
  }

  char buf[96];
  fitText(LABEL, m.title && *m.title ? m.title : "Music", buf, sizeof buf, 330);
  drawText(p, LABEL, buf, CX, MUSIC_TITLE_Y, k.white);
  fitText(LABEL, m.artist ? m.artist : "", buf, sizeof buf, 300);
  drawText(p, LABEL, buf, CX, MUSIC_ARTIST_Y, k.whisker);

  // Buttons: back, play/pause (big, red), skip
  const uint16_t off = k.darkRed;
  for (int i = 0; i < 3; i++) {
    const float x = CX + (i - 1) * MUSIC_BTN_DX, y = MUSIC_BTN_Y;
    const bool hot = m.pressed == i;
    const float r = i == 1 ? MUSIC_PLAY_R : MUSIC_SIDE_R;
    uint16_t disc = !m.linked ? off : hot ? k.white : (i == 1 ? k.red : k.bg);
    uint16_t ink = hot ? k.red : k.white;
    if (i != 1 && !hot && m.linked) p.circle(x, y, r + 3, k.whisker);   // thin ring
    p.circle(x, y, r, disc);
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
  if (!m.linked) drawText(p, LABEL, "connecting...", CX, 10, k.whisker);
}

}  // namespace cat

// photo_ui.h - the photo screen: a round picture from the phone that turns
// slowly like a record (or stays upright when Orbit swings on a keychain).
//
// Pure C++ like face.h and ui.h, so tools/preview_cat.cpp can render it on a PC.
#pragma once
#include "ui.h"

namespace cat {

// The phone sends a square JPEG of PHOTO_N x PHOTO_N pixels, already cut to the
// part the person chose. 464 = 29 x 16, so the JPEG has whole 16-pixel blocks;
// it is stretched by 466/464 to fill the screen.
constexpr int PHOTO_N = 464;
constexpr float PHOTO_R = N / 2.0f;    // the round screen's radius
constexpr float PHOTO_RIM = 5;         // thin red ring around the edge

// Spin modes (COMMAND spin=0..4), turns per second for 1..3
enum : uint8_t { SPIN_STILL = 0, SPIN_SLOW = 1, SPIN_MEDIUM = 2, SPIN_FAST = 3, SPIN_UPRIGHT = 4 };
constexpr float SPIN_RAD_S[4] = {0.f, 6.2831853f / 60.f, 6.2831853f / 20.f, 6.2831853f / 8.f};

struct PhotoView {
  const uint16_t* img = nullptr;   // PHOTO_N x PHOTO_N RGB565, or nullptr
  float angle = 0;                 // radians, clockwise on the screen
};

// Screen pixel -> face pixel (the inverse of Pen::map), as in drawImage().
inline void screenToFacePx(int rot, float px, float py, float& x, float& y) {
  switch (rot & 3) {
    case 0: x = px;         y = py;         break;
    case 1: x = py;         y = N - 1 - px; break;
    case 2: x = N - 1 - px; y = N - 1 - py; break;
    default: x = N - 1 - py; y = px;        break;
  }
}

template <class G>
void drawPhoto(Pen<G>& p, const Colors& k, const PhotoView& v) {
  const float c = (N - 1) / 2.0f;
  if (!v.img) {
    drawText(p, LABEL, "no photo yet", CX, 200, k.white);
    drawText(p, LABEL, "send one from the app", CX, 236, k.whisker);
    return;
  }
  // Screen (px, py) -> picture (u, w): undo the face rotation, turn back by
  // `angle` around the centre, and scale 466 -> 464. All of it is affine, so
  // each row only needs a start point and a step (16.16 fixed point).
  const float cs = cosf(v.angle), sn = sinf(v.angle);
  const float sc = (float)PHOTO_N / N, pc = (PHOTO_N - 1) / 2.0f;
  auto src = [&](float px, float py, float& u, float& w) {
    float x, y;
    screenToFacePx(p.rot, px, py, x, y);
    x -= c; y -= c;
    u = (cs * x + sn * y) * sc + pc + 0.5f;
    w = (-sn * x + cs * y) * sc + pc + 0.5f;
  };
  const uint16_t* img = v.img;
  const float R = PHOTO_R, Rin = PHOTO_R - PHOTO_RIM;
  for (int py = p.y0; py < p.y1; py++) {
    const float dy = py - c;
    if (dy * dy >= R * R) continue;
    const float half = sqrtf(R * R - dy * dy);
    const int xa = Pen<G>::clampX(c - half), xb = Pen<G>::clampX(c + half + 1);
    float u0, w0, u1, w1;
    src(xa, py, u0, w0);
    src(xa + 1, py, u1, w1);
    int32_t u = (int32_t)(u0 * 65536.f), w = (int32_t)(w0 * 65536.f);
    const int32_t du = (int32_t)((u1 - u0) * 65536.f), dw = (int32_t)((w1 - w0) * 65536.f);
    uint16_t* row = p.row(py);
    for (int px = xa; px <= xb; px++, u += du, w += dw) {
      int iu = u >> 16, iw = w >> 16;
      if ((unsigned)iu >= (unsigned)PHOTO_N) iu = iu < 0 ? 0 : PHOTO_N - 1;
      if ((unsigned)iw >= (unsigned)PHOTO_N) iw = iw < 0 ? 0 : PHOTO_N - 1;
      row[px] = img[iw * PHOTO_N + iu];
    }
    // Red rim: only the few pixels near both ends of the row
    const float inHalf = dy * dy < Rin * Rin ? sqrtf(Rin * Rin - dy * dy) : 0.f;
    const int ia = (int)(c - inHalf) - 1, ib = (int)(c + inHalf) + 1;
    for (int px = xa; px <= xb; px++) {
      if (inHalf > 0.f && px == ia + 1 && ib > ia + 1) px = ib;   // skip the middle
      const float dx = px - c, r = sqrtf(dx * dx + dy * dy);
      const float cov = fminf(1.f, fmaxf(0.f, r - Rin + 0.5f));
      Pen<G>::mix(row[px], k.red, cov);
    }
  }
}

}  // namespace cat

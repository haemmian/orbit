// face.h - draws Orbit's cat face. The whole round screen is the face; the
// 3D-printed case adds the ears above it.
//
// Pure C++ (no Arduino dependency): the face is drawn through a small "Pen"
// into a plain RGB565 strip with smooth (anti-aliased) edges, so the same code
// also runs on a PC for previews (tools/preview_cat.cpp).
//
// Coordinates are "face coordinates": 0..465, x to the right, y down to the
// chin. FACE_ROTATION in CatFace.ino turns them to match how the board sits
// in the case.
#pragma once
#include <stdint.h>
#include <math.h>

namespace cat {

constexpr int N = 466;          // screen width and height in pixels
constexpr float CX = N / 2.0f;  // centre

static inline uint16_t rgb(int r, int g, int b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// Red, black and white with almost nothing else, the "phantom thief" palette.
// Black is free on an AMOLED (pixels off), so the face is mostly black.
struct Colors {
  uint16_t bg      = rgb(0, 0, 0);
  uint16_t white   = rgb(245, 244, 238);
  uint16_t red     = rgb(232, 16, 32);
  uint16_t darkRed = rgb(105, 0, 12);
  uint16_t pupil   = rgb(8, 0, 0);
  uint16_t whisker = rgb(150, 150, 150);
  uint16_t zzz     = rgb(200, 200, 210);
};

enum class Eyes : uint8_t { Open, Wide, ClosedSleep, ClosedHappy, Spiral };
enum class Mouth : uint8_t { CatW, OpenSmile, Frown, Wobbly, SmallO };

struct Heart { float x, y, size, life; };

// Everything the face needs to know for one frame.
struct FaceState {
  float lookX = 0, lookY = 0;   // where the pupils look, -1..1 (+y = towards the chin)
  float lid = 0;                // upper eyelid: 0 open .. 1 closed
  Eyes eyes = Eyes::Open;
  Mouth mouth = Mouth::CatW;
  bool angry = false;           // slanted brows (annoyed)
  bool blush = false;
  float spin = 0;               // spiral eyes rotation (radians)
  float twitch = -1;            // ear-twitch marks, time in seconds, <0 = none
  float zzz = -1;               // floating Zs, time in seconds, <0 = none
  float slash = -1;             // red diagonal wipe progress 0..1, <0 = none
  float time = 0;               // seconds, for wobbles
  static constexpr int MAX_HEARTS = 10;
  Heart hearts[MAX_HEARTS];
  int nHearts = 0;
};

// One horizontal strip of the screen, N pixels wide, plain RGB565.
struct Strip { uint16_t* buf; };

// ---- Pen: draws in face coordinates into one horizontal strip of the screen.
// Every shape is anti-aliased: pixels on an edge are mixed with what is behind
// them according to how much of the pixel the shape covers.
template <class G>
struct Pen {
  G* g;
  int rot;        // 0..3, quarter turns clockwise
  int y0, y1;     // screen rows held by the strip: [y0, y1)

  void map(float x, float y, float& px, float& py) const {
    switch (rot & 3) {
      case 0: px = x;         py = y;         break;
      case 1: px = N - 1 - y; py = x;         break;
      case 2: px = N - 1 - x; py = N - 1 - y; break;
      default: px = y;        py = N - 1 - x; break;
    }
  }

  uint16_t* row(int y) const { return g->buf + (y - y0) * N; }
  // cov: 0..1, how much of the pixel is covered.
  static void mix(uint16_t& d, uint16_t c, float cov) {
    if (cov <= 0.f) return;
    if (cov >= 1.f) { d = c; return; }
    int a = (int)(cov * 32.f + 0.5f);
    int r = d >> 11, gr = (d >> 5) & 63, b = d & 31;
    r += (((c >> 11) - r) * a) >> 5;
    gr += ((((c >> 5) & 63) - gr) * a) >> 5;
    b += (((c & 31) - b) * a) >> 5;
    d = (uint16_t)(r << 11 | gr << 5 | b);
  }
  static int clampX(float x) { return x < 0 ? 0 : x > N - 1 ? N - 1 : (int)x; }
  int top(float y) const { int i = (int)floorf(y); return i > y0 ? i : y0; }
  int bottom(float y) const { int i = (int)ceilf(y); return i < y1 - 1 ? i : y1 - 1; }

  void circle(float x, float y, float r, uint16_t c) { ellipse(x, y, r, r, c); }

  void ellipse(float x, float y, float rx, float ry, uint16_t c) {
    if (rx < 0.5f || ry < 0.5f) return;
    if (rot & 1) { float t = rx; rx = ry; ry = t; }
    float px, py;
    map(x, y, px, py);
    const float irx2 = 1 / (rx * rx), iry2 = 1 / (ry * ry);
    const float orx = rx + 1, ory = ry + 1, nrx = rx - 1, nry = ry - 1;
    for (int yy = top(py - ory), ye = bottom(py + ory); yy <= ye; yy++) {
      const float dy = yy - py;
      float t = 1 - dy * dy / (ory * ory);
      if (t <= 0) continue;
      const float ho = orx * sqrtf(t);                 // outside this: nothing
      float hi = -1;                                   // inside this: solid
      if (nrx > 0 && nry > 0 && (t = 1 - dy * dy / (nry * nry)) > 0) hi = nrx * sqrtf(t);
      if (px + ho < 0 || px - ho > N - 1) continue;
      uint16_t* d = row(yy);
      for (int xx = clampX(px - ho), xe = clampX(px + ho + 1); xx <= xe; xx++) {
        const float dx = xx - px;
        if (fabsf(dx) <= hi) { d[xx] = c; continue; }
        const float f = dx * dx * irx2 + dy * dy * iry2;
        const float gx = dx * irx2, gy = dy * iry2;
        const float len = sqrtf(gx * gx + gy * gy);
        // Distance to the edge, first-order approximation.
        mix(d[xx], c, len > 1e-6f ? 0.5f - (f - 1) / (2 * len) : 1.f);
      }
    }
  }

  // Filled convex shape with n corners (either winding).
  void convex(const float* xs, const float* ys, int n, uint16_t c) {
    float px[4], py[4], ex[4], ey[4], eo[4], area = 0, lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < n; i++) {
      map(xs[i], ys[i], px[i], py[i]);
      lo = fminf(lo, py[i]); hi = fmaxf(hi, py[i]);
    }
    for (int i = 0; i < n; i++) {
      int j = (i + 1) % n;
      area += px[i] * py[j] - px[j] * py[i];
    }
    const float sgn = area < 0 ? -1.f : 1.f;
    int m = 0;
    for (int i = 0; i < n; i++) {   // edges as "distance outside" = ex*x + ey*y + eo
      int j = (i + 1) % n;
      float dx = px[j] - px[i], dy = py[j] - py[i], len = sqrtf(dx * dx + dy * dy);
      if (len < 1e-3f) continue;
      ex[m] = sgn * dy / len; ey[m] = -sgn * dx / len;
      eo[m] = -(ex[m] * px[i] + ey[m] * py[i]);
      m++;
    }
    for (int yy = top(lo - 1), ye = bottom(hi + 1); yy <= ye; yy++) {
      float a = 0, b = N - 1, ia = 0, ib = N - 1;   // [a,b] touched, [ia,ib] solid
      for (int i = 0; i < m; i++) {
        const float k = ey[i] * yy + eo[i];
        if (fabsf(ex[i]) < 1e-4f) {
          if (k >= 0.5f) b = -1;
          if (k > -0.5f) ib = -1;
        } else {
          const float xo = (0.5f - k) / ex[i], xi = (-0.5f - k) / ex[i];
          if (ex[i] > 0) { b = fminf(b, xo); ib = fminf(ib, xi); }
          else           { a = fmaxf(a, xo); ia = fmaxf(ia, xi); }
        }
      }
      if (a > b) continue;
      uint16_t* d = row(yy);
      for (int xx = (int)ceilf(a), xe = (int)floorf(b); xx <= xe; xx++) {
        if (xx >= ia && xx <= ib) { d[xx] = c; continue; }
        float cov = 1;
        for (int i = 0; i < m; i++)
          cov = fminf(cov, 0.5f - (ex[i] * xx + ey[i] * yy + eo[i]));
        mix(d[xx], c, cov);
      }
    }
  }
  void tri(float ax, float ay, float bx, float by, float cx, float cy, uint16_t c) {
    const float xs[] = {ax, bx, cx}, ys[] = {ay, by, cy};
    convex(xs, ys, 3, c);
  }
  void quad(float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy,
            uint16_t c) {
    const float xs[] = {ax, bx, cx, dx}, ys[] = {ay, by, cy, dy};
    convex(xs, ys, 4, c);
  }

  // Thick line with round ends.
  void line(float ax, float ay, float bx, float by, float w, uint16_t c) {
    float x0, y0_, x1, y1_;
    map(ax, ay, x0, y0_); map(bx, by, x1, y1_);
    const float h = w * 0.5f, o = h + 0.5f;
    const float dx = x1 - x0, dy = y1_ - y0_, l2 = dx * dx + dy * dy;
    const float il2 = l2 > 1e-6f ? 1 / l2 : 0;
    const float reach = fabsf(dy) > 1e-3f ? o * sqrtf(l2) / fabsf(dy) : 1e6f;
    const float lx = fminf(x0, x1) - o, hx = fmaxf(x0, x1) + o;
    for (int yy = top(fminf(y0_, y1_) - o), ye = bottom(fmaxf(y0_, y1_) + o); yy <= ye; yy++) {
      float a = lx, b = hx;
      if (reach < 1e6f) {   // only the part of the row near the line
        const float mid = x0 + (yy - y0_) * dx / dy;
        a = fmaxf(a, mid - reach); b = fminf(b, mid + reach);
      }
      if (a > b || b < 0 || a > N - 1) continue;
      uint16_t* d = row(yy);
      for (int xx = clampX(a), xe = clampX(b + 1); xx <= xe; xx++) {
        const float qx = xx - x0, qy = yy - y0_;
        float t = (qx * dx + qy * dy) * il2;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const float ux = qx - t * dx, uy = qy - t * dy, d2 = ux * ux + uy * uy;
        if (d2 < o * o) mix(d[xx], c, o - sqrtf(d2));
      }
    }
  }
  // Thick arc of a circle, angles in radians (0 = right, +pi/2 = down, less than
  // a full turn), with round ends.
  void arc(float cx, float cy, float r, float a0, float a1, float w, uint16_t c) {
    const float am = (a0 + a1) * 0.5f, half = fabsf(a1 - a0) * 0.5f;
    float px, py, ex0, ey0, ex1, ey1, mx, my;
    map(cx, cy, px, py);
    map(cx + r * cosf(a0), cy + r * sinf(a0), ex0, ey0);
    map(cx + r * cosf(a1), cy + r * sinf(a1), ex1, ey1);
    map(cx + cosf(am), cy + sinf(am), mx, my);
    mx -= px; my -= py;                       // unit vector to the arc's middle
    const float ch = cosf(half), h = w * 0.5f, o = h + 0.5f;
    const float out2 = (r + o) * (r + o), in2 = r > o ? (r - o) * (r - o) : 0;
    for (int yy = top(py - r - o), ye = bottom(py + r + o); yy <= ye; yy++) {
      const float dy = yy - py, t = out2 - dy * dy;
      if (t <= 0) continue;
      const float hw = sqrtf(t);
      if (px + hw < 0 || px - hw > N - 1) continue;
      uint16_t* d = row(yy);
      for (int xx = clampX(px - hw), xe = clampX(px + hw + 1); xx <= xe; xx++) {
        const float dx = xx - px, d2 = dx * dx + dy * dy;
        if (d2 > out2 || d2 < in2) continue;
        const float len = sqrtf(d2);
        float dist;
        if (dx * mx + dy * my >= ch * len) {
          dist = fabsf(len - r);
        } else {
          const float ax = xx - ex0, ay = yy - ey0, bx = xx - ex1, by = yy - ey1;
          dist = sqrtf(fminf(ax * ax + ay * ay, bx * bx + by * by));
        }
        mix(d[xx], c, o - dist);
      }
    }
  }
};

// ---- Face layout ------------------------------------------------------------
constexpr float EYE_Y = 200, EYE_DX = 98;     // eye centres at CX -/+ EYE_DX
constexpr float EYE_RX = 74, EYE_RY = 80;
constexpr float IRIS_R = 50, LOOK_X = 20, LOOK_Y = 22;
constexpr float NOSE_Y = 292;
constexpr float PI_F = 3.14159265f;

template <class G>
void drawEye(Pen<G>& p, const FaceState& s, const Colors& k, float cx, float cy, int side) {
  const float cyc = cy;
  switch (s.eyes) {
    case Eyes::ClosedSleep:   // a soft downward curve
      p.arc(cx, cyc - 34, 58, 0.25f * PI_F, 0.75f * PI_F, 11, k.white);
      return;
    case Eyes::ClosedHappy:   // ^ ^
      p.arc(cx, cyc + 34, 56, 1.22f * PI_F, 1.78f * PI_F, 13, k.white);
      return;
    case Eyes::Spiral: {
      p.ellipse(cx, cyc, EYE_RX, EYE_RY, k.white);
      float px = cx, py = cyc;
      const int n = 110;
      for (int i = 1; i <= n; i++) {
        float t = (float)i / n;
        float r = 5 + 60 * t, a = side * (s.spin + t * 2.6f * 2 * PI_F);
        float x = cx + r * cosf(a), y = cyc + r * sinf(a) * (EYE_RY / EYE_RX);
        p.line(px, py, x, y, 8, k.red);
        px = x; py = y;
      }
      return;
    }
    default: break;
  }

  const bool wide = s.eyes == Eyes::Wide;
  const float rx = EYE_RX * (wide ? 1.08f : 1.f), ry = EYE_RY * (wide ? 1.08f : 1.f);
  const float look = wide ? 0.4f : 1.f;
  const float ix = cx + s.lookX * LOOK_X * look, iy = cyc + s.lookY * LOOK_Y * look;

  p.ellipse(cx, cyc, rx, ry, k.white);
  if (wide) {
    p.circle(ix, iy, IRIS_R * 0.72f, k.red);
    p.circle(ix, iy, 9, k.pupil);
    p.circle(ix - 12, iy - 14, 8, k.white);
  } else {
    p.circle(ix, iy, IRIS_R, k.red);
    p.ellipse(ix, iy, 15, 38, k.pupil);            // cat slit pupil
    p.circle(ix - 17, iy - 22, 13, k.white);       // shine
    p.circle(ix + 18, iy + 19, 6, k.white);
  }

  // Upper eyelid: cover the top of the eye in black, then draw the lid edge.
  if (s.lid > 0.01f && !wide) {
    if (s.lid > 0.93f) {    // fully closed during a blink
      p.ellipse(cx, cyc, rx + 2, ry + 2, k.bg);
      p.arc(cx, cyc - 34, 58, 0.25f * PI_F, 0.75f * PI_F, 11, k.white);
      return;
    }
    float ly = cyc - ry + 2 * ry * s.lid;
    p.quad(cx - rx - 4, cyc - ry - 6, cx + rx + 4, cyc - ry - 6, cx + rx + 4, ly, cx - rx - 4, ly,
           k.bg);
    float t = (ly - cyc) / ry;
    float hw = rx * sqrtf(fmaxf(0.f, 1 - t * t));
    p.line(cx - hw, ly, cx + hw, ly, 8, k.white);
  }

  // Annoyed: a slanted black cut over the inner top of the eye + a red brow.
  if (s.angry) {
    float ox = cx + side * (rx + 10), inx = cx - side * (rx + 10);   // outer, inner (nose side)
    float oy = cyc - ry * 0.80f, iny = cyc - ry * 0.12f;
    p.quad(ox, cyc - ry - 12, inx, cyc - ry - 12, inx, iny, ox, oy, k.bg);
    p.line(ox - side * 14, oy - 14, inx + side * 6, iny - 16, 14, k.red);
  }
}

template <class G>
void drawHeart(Pen<G>& p, float x, float y, float s, uint16_t c) {
  p.circle(x - s * 0.5f, y - s * 0.25f, s * 0.58f, c);
  p.circle(x + s * 0.5f, y - s * 0.25f, s * 0.58f, c);
  p.tri(x - s * 1.06f, y - s * 0.02f, x + s * 1.06f, y - s * 0.02f, x, y + s * 1.15f, c);
}

template <class G>
void drawZ(Pen<G>& p, float x, float y, float s, uint16_t c) {
  float w = fmaxf(4.f, s * 0.28f);
  p.line(x - s, y - s, x + s, y - s, w, c);
  p.line(x + s, y - s, x - s, y + s, w, c);
  p.line(x - s, y + s, x + s, y + s, w, c);
}

template <class G>
void drawFace(Pen<G>& p, const FaceState& s, const Colors& k) {
  if (s.blush) {
    p.ellipse(CX - 132, 292, 34, 16, k.darkRed);
    p.ellipse(CX + 132, 292, 34, 16, k.darkRed);
  }

  drawEye(p, s, k, CX - EYE_DX, EYE_Y, -1);
  drawEye(p, s, k, CX + EYE_DX, EYE_Y, +1);

  // Whiskers
  const float wig = s.twitch >= 0 ? 5 * sinf(s.twitch * 40) : 0;
  for (int side = -1; side <= 1; side += 2) {
    const float b = CX + side * 70;
    p.line(b, 310, CX + side * 182, 286 + wig, 4, k.whisker);
    p.line(b, 324, CX + side * 188, 326 - wig, 4, k.whisker);
    p.line(b + side * 4, 338, CX + side * 176, 366 + wig, 4, k.whisker);
  }

  // Mouth (drawn before the nose so the nose sits on top)
  const float my = NOSE_Y + 22;
  switch (s.mouth) {
    case Mouth::CatW:
      p.line(CX, NOSE_Y + 12, CX, my, 6, k.white);
      p.arc(CX - 19, my, 19, 0, PI_F, 7, k.white);
      p.arc(CX + 19, my, 19, 0, PI_F, 7, k.white);
      break;
    case Mouth::OpenSmile:
      p.ellipse(CX, my, 40, 38, k.darkRed);
      p.quad(CX - 44, NOSE_Y - 18, CX + 44, NOSE_Y - 18, CX + 44, my, CX - 44, my, k.bg);
      p.ellipse(CX, my + 24, 20, 11, k.red);
      p.line(CX - 40, my, CX + 40, my, 7, k.white);
      break;
    case Mouth::Frown:
      p.arc(CX, my + 38, 34, 1.25f * PI_F, 1.75f * PI_F, 7, k.white);
      break;
    case Mouth::Wobbly: {
      float px = CX - 44, py = my + 8 + 7 * sinf(-44 * 0.16f + s.time * 9);
      for (int i = 1; i <= 36; i++) {
        float x = CX - 44 + 88.f * i / 36;
        float y = my + 8 + 7 * sinf((x - CX) * 0.16f + s.time * 9);
        p.line(px, py, x, y, 6, k.white);
        px = x; py = y;
      }
      break;
    }
    case Mouth::SmallO:
      p.circle(CX, my + 12, 17, k.white);
      p.circle(CX, my + 12, 10, k.darkRed);
      break;
  }

  // Nose: small rounded red triangle
  p.tri(CX - 15, NOSE_Y - 3, CX + 15, NOSE_Y - 3, CX, NOSE_Y + 11, k.red);
  p.line(CX - 15, NOSE_Y - 3, CX + 15, NOSE_Y - 3, 9, k.red);
  p.line(CX + 15, NOSE_Y - 3, CX, NOSE_Y + 11, 9, k.red);
  p.line(CX, NOSE_Y + 11, CX - 15, NOSE_Y - 3, 9, k.red);

  // Ear twitch: little motion marks at the top edge, right under the case's ears.
  if (s.twitch >= 0 && fmodf(s.twitch, 0.16f) < 0.10f) {
    for (int side = -1; side <= 1; side += 2) {
      float base = -PI_F / 2 + side * 0.68f;
      for (int j = -1; j <= 1; j++) {
        float a = base + j * 0.16f;
        p.line(CX + 192 * cosf(a), CX + 192 * sinf(a), CX + 220 * cosf(a), CX + 220 * sinf(a), 6,
               k.red);
      }
    }
  }

  // Floating Zs
  if (s.zzz >= 0) {
    for (int i = 0; i < 3; i++) {
      float t = fmodf(s.zzz * 0.45f + i / 3.f, 1.f);
      float sz = 8 + 10 * t;
      drawZ(p, 282 + 56 * t, 190 - 122 * t, sz, k.zzz);
    }
  }

  for (int i = 0; i < s.nHearts; i++) {
    const Heart& h = s.hearts[i];
    float sz = h.size * fminf(1.f, h.life * 2.5f);
    if (sz > 2) drawHeart(p, h.x, h.y, sz, k.red);
  }

  // Persona-style red slash that sweeps across on a mood change.
  if (s.slash >= 0 && s.slash <= 1) {
    float X = -260 + s.slash * (N + 520);
    const float lean = 120, half = 52;
    p.quad(X - half + lean, -10, X + half + lean, -10, X + half - lean, N + 10,
           X - half - lean, N + 10, k.red);
    p.quad(X + half + lean, -10, X + half + 16 + lean, -10, X + half + 16 - lean, N + 10,
           X + half - lean, N + 10, k.white);
  }
}

}  // namespace cat

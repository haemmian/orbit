// water.h - water physics and renderer for a round display of any size.
// Pure C++ with no Arduino dependency, so the same code also builds on a PC
// for previews (see tools/preview.cpp).
#pragma once
#include <stdint.h>
#include <math.h>

namespace water {

// ---- Look -------------------------------------------------------------------
struct Style {
  uint8_t airTop[3]    = {0, 0, 0};       // AMOLED: true black above the water saves power
  uint8_t airBottom[3] = {4, 8, 18};
  uint8_t foam[3]      = {200, 240, 255}; // thin bright line on the surface
  uint8_t shallow[3]   = {30, 170, 245};  // water colour just below the surface
  uint8_t deep[3]      = {4, 30, 105};    // water colour at the bottom
  float   foamPx       = 0.012f;          // surface line thickness, as a fraction of the diameter
};

// ---- Feel -------------------------------------------------------------------
struct Physics {
  float tiltHz       = 1.3f;   // how fast the surface swings back to level
  float tiltDamping  = 0.18f;  // 0 = swings forever, 1 = no overshoot
  float sloshHz      = 2.2f;   // the "bulge in the middle" wave
  float sloshDamping = 0.08f;
  float sloshDrive   = 0.9f;   // how much turning the device excites the wave
  float maxSlosh     = 0.10f;  // as a fraction of the diameter
  float flatG        = 0.30f;  // below this in-plane g the device counts as lying flat
};

static inline uint16_t rgb565(int r, int g, int b, bool swap) {
  uint16_t v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
  return swap ? (uint16_t)((v >> 8) | (v << 8)) : v;
}

static inline float wrapPi(float a) {
  while (a > 3.14159265f) a -= 6.2831853f;
  while (a < -3.14159265f) a += 6.2831853f;
  return a;
}

// N = display width/height in pixels (round panel inscribed in an N x N square).
// SWAP = store pixels byte-swapped (for raw SPI pushes); false for Arduino_GFX.
template <int N, bool SWAP = false>
class Sim {
 public:
  static constexpr int SIZE = N;
  static constexpr int TBL = 2 * N;   // surface table covers -N..N px along the surface
  Style style;
  Physics phys;

  // State. angle = direction of "down" on the screen, 0 = towards the bottom edge.
  float angle = 0, angVel = 0;
  float slosh = 0, sloshVel = 0;   // in pixels
  float time = 0;

  void begin() { buildTables(); }

  // gx, gy: direction gravity pulls, in screen coordinates and g units
  // (+x = right edge of the display, +y = bottom edge). dt in seconds.
  void update(float gx, float gy, float dt) {
    if (dt > 0.05f) dt = 0.05f;
    float inPlane = sqrtf(gx * gx + gy * gy);
    // When the display lies flat, gravity points into the screen and the
    // in-plane direction is noise. Keep the last angle and let it settle.
    if (inPlane > phys.flatG) target_ = atan2f(gx, gy);

    const float w1 = 6.2831853f * phys.tiltHz;
    const float w2 = 6.2831853f * phys.sloshHz;
    const float px = N / 160.0f;   // tuned on a 160 px screen, scaled to this one
    // Damped spring pulls the surface towards level: it lags, overshoots and settles.
    float err = wrapPi(target_ - angle);
    float acc = w1 * w1 * err - 2.f * phys.tiltDamping * w1 * angVel;
    angVel += acc * dt;
    angle = wrapPi(angle + angVel * dt);

    // Second sloshing mode, kicked by the surface's angular acceleration.
    float sAcc = -w2 * w2 * slosh - 2.f * phys.sloshDamping * w2 * sloshVel
                 + phys.sloshDrive * acc * 2.0f * px;
    sloshVel += sAcc * dt;
    slosh += sloshVel * dt;
    const float lim = phys.maxSlosh * N;
    if (slosh > lim) { slosh = lim; sloshVel = 0; }
    if (slosh < -lim) { slosh = -lim; sloshVel = 0; }
    time += dt;
  }

  // Call once per frame before render(): works out this frame's surface shape.
  void prepare() {
    const float s = sinf(angle), c = cosf(angle);
    dx_ = (int32_t)lrintf(s * 256); dy_ = (int32_t)lrintf(c * 256);   // "down"
    const float px = N / 160.0f;
    const float ripple = (0.25f + fminf(1.5f, fabsf(angVel) * 0.8f)) * px;
    for (int i = 0; i < TBL; i++) {
      float sp = (float)(i - N) / px;        // position along the surface, in 160-px units
      float u = (float)(i - N) / (N * 0.5f); // -1 .. 1 across the glass
      float off = slosh * cosf(3.14159265f * u)
                + ripple * sinf(0.11f * sp + 4.1f * time)
                + 0.5f * ripple * sinf(0.23f * sp - 5.3f * time);
      surf_[i] = (int32_t)lrintf(off * 512);
    }
  }

  // Draws rows [y0, y0 + rows) into buf (N * rows pixels, RGB565).
  // Rendering in strips keeps the buffer small enough for fast internal RAM.
  void render(uint16_t* buf, int y0, int rows) {
    // Fixed point: coordinates are doubled so the centre is an integer, and
    // direction vectors are scaled by 256. Products are x512.
    const int32_t dx = dx_, dy = dy_, ux = dy_, uy = -dx_;
    const int32_t rOut = (N - 1) * (N - 1);
    for (int r = 0; r < rows; r++) {
      const int y = y0 + r;
      const int32_t Y2 = 2 * y - (N - 1);
      const int32_t yd = Y2 * dy, yu = Y2 * uy;
      uint16_t* row = buf + r * N;
      const uint16_t airCol = air_[y];
      for (int x = 0; x < N; x++) {
        const int32_t X2 = 2 * x - (N - 1);
        if (X2 * X2 + Y2 * Y2 > rOut) { row[x] = 0; continue; }   // outside the round glass
        int32_t along = ((X2 * ux + yu) >> 9) + N;                 // table index along the surface
        if (along < 0) along = 0; else if (along >= TBL) along = TBL - 1;
        int32_t depth = X2 * dx + yd + surf_[along];               // x512, >0 = under water
        if (depth < 0) { row[x] = airCol; continue; }
        int32_t dpx = depth >> 9;
        row[x] = dpx < foam_ ? foamCol_ : waterLut_[dpx >= N ? N - 1 : dpx];
      }
    }
  }

  // Convenience for small screens: whole frame at once.
  void render(uint16_t* fb) { prepare(); render(fb, 0, N); }

 private:
  float target_ = 0;
  int32_t dx_ = 0, dy_ = 256;
  int32_t surf_[TBL];
  uint16_t waterLut_[N];
  uint16_t air_[N];
  uint16_t foamCol_ = 0;
  int foam_ = 2;

  static int mix(int a, int b, float t) { return (int)(a + (b - a) * t); }

  void buildTables() {
    for (int i = 0; i < N; i++) {
      float t = fminf(1.f, i / (N * 0.69f));
      t = t * (2 - t);  // ease out: colour changes quickly near the surface
      waterLut_[i] = rgb565(mix(style.shallow[0], style.deep[0], t),
                            mix(style.shallow[1], style.deep[1], t),
                            mix(style.shallow[2], style.deep[2], t), SWAP);
      float a = i / (float)(N - 1);
      air_[i] = rgb565(mix(style.airTop[0], style.airBottom[0], a),
                       mix(style.airTop[1], style.airBottom[1], a),
                       mix(style.airTop[2], style.airBottom[2], a), SWAP);
    }
    foamCol_ = rgb565(style.foam[0], style.foam[1], style.foam[2], SWAP);
    foam_ = (int)(style.foamPx * N + 0.5f);
    if (foam_ < 2) foam_ = 2;
  }
};

}  // namespace water

// slide.h - the page change after a swipe: the old page slides out and the new
// one slides in after it, in the direction the finger moved, with a thin red
// seam between them. Both pages are drawn once into full frames in PSRAM; each
// animation frame only copies rows out of them (no drawing), so it runs as fast
// as the panel takes pixels.
//
// Pure C++ apart from ps_malloc/millis, so the copying can be checked on a PC.
#pragma once
#include <stdint.h>
#include <string.h>
#include "face.h"   // cat::N

namespace slide {

constexpr int N = cat::N;
constexpr uint32_t DURATION_MS = 280;
constexpr int SEAM = 6;   // px

uint16_t* from = nullptr;   // the page that leaves
uint16_t* to = nullptr;     // the page that comes in

#ifdef ARDUINO
// Two 466 x 466 frames, 424 KB each, in PSRAM. Made once, on the first swipe.
inline bool ready() {
  if (!from) from = (uint16_t*)ps_malloc(N * N * sizeof(uint16_t));
  if (!to) to = (uint16_t*)ps_malloc(N * N * sizeof(uint16_t));
  return from && to;
}
#endif

// Finger direction in face coordinates -> how the content moves on the panel.
inline void direction(char dir, int rot, int& dx, int& dy) {
  int fx = dir == 'L' ? -1 : dir == 'R' ? 1 : 0;
  int fy = dir == 'U' ? -1 : dir == 'D' ? 1 : 0;
  switch (rot & 3) {   // same turn as cat::Pen::map
    case 0: dx = fx;  dy = fy;  break;
    case 1: dx = -fy; dy = fx;  break;
    case 2: dx = -fx; dy = -fy; break;
    default: dx = fy; dy = -fx; break;
  }
}

// Rows [y, y + rows) of the picture with the old page moved by o pixels.
inline void compose(int dx, int dy, int o, int y, int rows, uint16_t* out, uint16_t seam) {
  for (int r = 0; r < rows; r++) {
    const int py = y + r;
    uint16_t* d = out + r * N;
    if (dx < 0) {        // moves left: new page comes in from the right
      memcpy(d, from + py * N + o, (N - o) * 2);
      memcpy(d + N - o, to + py * N, o * 2);
    } else if (dx > 0) { // moves right: new page from the left
      memcpy(d, to + py * N + N - o, o * 2);
      memcpy(d + o, from + py * N, (N - o) * 2);
    } else if (dy < 0) { // moves up: new page from below
      const int sy = py + o;
      memcpy(d, sy < N ? from + sy * N : to + (sy - N) * N, N * 2);
    } else {             // moves down: new page from above
      const int sy = py - o;
      memcpy(d, sy >= 0 ? from + sy * N : to + (sy + N) * N, N * 2);
    }
    if (o <= 0 || o >= N) continue;
    if (dx) {
      const int sx = dx < 0 ? N - o : o;
      for (int x = sx - SEAM / 2; x < sx + SEAM / 2; x++)
        if (x >= 0 && x < N) d[x] = seam;
    } else {
      const int sy = dy < 0 ? N - o : o;
      if (py >= sy - SEAM / 2 && py < sy + SEAM / 2)
        for (int x = 0; x < N; x++) d[x] = seam;
    }
  }
}

// Ease out: fast start, soft landing.
inline float ease(float t) { const float u = 1 - t; return 1 - u * u * u; }

#ifdef ARDUINO
// Plays the slide. strip: a buffer of stripRows x N pixels; push(y, buf, rows)
// sends rows to the panel. Ends on the new page, fully drawn.
template <class Push>
void run(char dir, int rot, uint16_t* strip, int stripRows, uint16_t seam, Push push) {
  int dx, dy;
  direction(dir, rot, dx, dy);
  const uint32_t t0 = millis();
  int frames = 0;
  for (;;) {
    const uint32_t el = millis() - t0;
    const int o = el >= DURATION_MS ? N : (int)(ease(el / (float)DURATION_MS) * N + 0.5f);
    for (int y = 0; y < N; y += stripRows) {
      const int rows = N - y < stripRows ? N - y : stripRows;
      compose(dx, dy, o, y, rows, strip, seam);
      push(y, strip, rows);
    }
    frames++;
    if (o >= N) break;
  }
  Serial.printf("slide %c: %d frames in %lu ms\n", dir, frames, (unsigned long)(millis() - t0));
}
#endif

}  // namespace slide

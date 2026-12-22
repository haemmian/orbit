// preview_cat.cpp - renders the cat face on a PC (no board needed).
// g++ -O2 -I.. preview_cat.cpp -o preview_cat && ./preview_cat   -> writes cat_<mood>.ppm
#include <cstdio>
#include <cstring>
#include <algorithm>
#include "../face.h"

int main() {
  using namespace cat;
  const int STRIP = 34;
  static uint16_t screen[N * N], sbuf[N * STRIP];
  Colors k;
  struct M { const char* name; FaceState s; };
  M m[8];
  m[0].name = "normal"; m[0].s.lookX = 0.3f; m[0].s.lookY = 0.6f;
  m[1].name = "sleepy"; m[1].s.lid = 0.5f;
  m[2].name = "dizzy"; m[2].s.eyes = Eyes::Spiral; m[2].s.mouth = Mouth::Wobbly; m[2].s.spin = 1;
  m[3].name = "annoyed"; m[3].s.angry = true; m[3].s.mouth = Mouth::Frown; m[3].s.lookY = -0.6f;
  m[4].name = "happy"; m[4].s.eyes = Eyes::ClosedHappy; m[4].s.mouth = Mouth::OpenSmile; m[4].s.blush = true;
  m[5].name = "pet"; m[5].s.eyes = Eyes::ClosedHappy; m[5].s.blush = true;
  m[5].s.nHearts = 3; m[5].s.hearts[0] = {150, 120, 20, 1}; m[5].s.hearts[1] = {330, 90, 16, 1}; m[5].s.hearts[2] = {240, 60, 22, 1};
  m[6].name = "asleep"; m[6].s.eyes = Eyes::ClosedSleep; m[6].s.zzz = 0.7f;
  m[7].name = "startled"; m[7].s.eyes = Eyes::Wide; m[7].s.mouth = Mouth::SmallO; m[7].s.twitch = 0.01f;
  for (auto& mm : m) {
    for (int y = 0; y < N; y += STRIP) {
      int rows = std::min(STRIP, N - y);
      Strip st{sbuf};
      std::fill(sbuf, sbuf + N * rows, k.bg);
      Pen<Strip> p{&st, 0, y, y + rows};
      drawFace(p, mm.s, k);
      memcpy(screen + y * N, sbuf, N * rows * 2);
    }
    char fn[64]; snprintf(fn, sizeof fn, "cat_%s.ppm", mm.name);
    FILE* f = fopen(fn, "wb"); fprintf(f, "P6 %d %d 255\n", N, N);
    for (int i = 0; i < N * N; i++) {
      int x = i % N, y = i / N; float dx = x - 232.5f, dy = y - 232.5f;
      uint16_t v = (dx * dx + dy * dy > 233 * 233) ? 0x4208 : screen[i];
      unsigned char px[3] = {(unsigned char)((v >> 11) << 3), (unsigned char)(((v >> 5) & 63) << 2), (unsigned char)((v & 31) << 3)};
      fwrite(px, 1, 3, f);
    }
    fclose(f);
  }
}

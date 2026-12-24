// preview_cat.cpp - renders the cat face and every other screen on a PC (no board needed).
// g++ -O2 -I.. preview_cat.cpp -o preview_cat && ./preview_cat   -> writes *.ppm
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <functional>
using std::max;   // ui.h uses Arduino's max()
#include "../face.h"
#include "../ui.h"
#include "../music_ui.h"
#include "../photo_ui.h"

using namespace cat;
static uint16_t screen[N * N];

static void render(const char* name, const std::function<void(Pen<Strip>&)>& draw) {
  const int STRIP = 34;
  static uint16_t sbuf[N * STRIP];
  Colors k;
  for (int y = 0; y < N; y += STRIP) {
    int rows = std::min(STRIP, N - y);
    Strip st{sbuf};
    std::fill(sbuf, sbuf + N * rows, k.bg);
    Pen<Strip> p{&st, 0, y, y + rows};
    draw(p);
    memcpy(screen + y * N, sbuf, N * rows * 2);
  }
  char fn[64];
  snprintf(fn, sizeof fn, "%s.ppm", name);
  FILE* f = fopen(fn, "wb");
  fprintf(f, "P6 %d %d 255\n", N, N);
  for (int i = 0; i < N * N; i++) {
    int x = i % N, y = i / N;
    float dx = x - 232.5f, dy = y - 232.5f;
    uint16_t v = (dx * dx + dy * dy > 233 * 233) ? 0x4208 : screen[i];
    unsigned char px[3] = {(unsigned char)((v >> 11) << 3), (unsigned char)(((v >> 5) & 63) << 2),
                           (unsigned char)((v & 31) << 3)};
    fwrite(px, 1, 3, f);
  }
  fclose(f);
}


int main() {
  Colors k;
  struct M { const char* name; FaceState s; };
  M m[9];
  m[0].name = "cat_normal"; m[0].s.lookX = 0.3f; m[0].s.lookY = 0.6f;
  m[1].name = "cat_sleepy"; m[1].s.lid = 0.5f;
  m[2].name = "cat_dizzy"; m[2].s.eyes = Eyes::Spiral; m[2].s.mouth = Mouth::Wobbly; m[2].s.spin = 1;
  m[3].name = "cat_annoyed"; m[3].s.angry = true; m[3].s.mouth = Mouth::Frown; m[3].s.lookY = -0.6f;
  m[4].name = "cat_happy"; m[4].s.eyes = Eyes::ClosedHappy; m[4].s.mouth = Mouth::OpenSmile; m[4].s.blush = true;
  m[5].name = "cat_pet"; m[5].s.eyes = Eyes::ClosedHappy; m[5].s.blush = true;
  m[5].s.nHearts = 3; m[5].s.hearts[0] = {150, 120, 20, 1}; m[5].s.hearts[1] = {330, 90, 16, 1}; m[5].s.hearts[2] = {240, 60, 22, 1};
  m[6].name = "cat_asleep"; m[6].s.eyes = Eyes::ClosedSleep; m[6].s.zzz = 0.7f;
  m[7].name = "cat_startled"; m[7].s.eyes = Eyes::Wide; m[7].s.mouth = Mouth::SmallO; m[7].s.twitch = 0.01f;
  m[8].name = "cat_tired"; m[8].s.lid = 0.62f; m[8].s.mouth = Mouth::Frown; m[8].s.lookY = 0.5f;
  for (auto& mm : m)
    render(mm.name, [&](Pen<Strip>& p) {
      drawFace(p, mm.s, k);
      if (!strcmp(mm.name, "cat_tired")) drawLowBatteryBadge(p, k, 0.3f);
    });

  BatteryInfo b; b.percent = 76; b.charging = true; b.usb = true; b.millivolts = 3987;
  b.fullInMin = 35;
  Settings s;
  render("status", [&](Pen<Strip>& p) { drawStatus(p, k, s, b, 0, -1); });
  BatteryInfo lo; lo.percent = 9; lo.millivolts = 3512;
  render("status_low", [&](Pen<Strip>& p) { drawStatus(p, k, s, lo, 0.2f, 4); });

  WatchView w; w.valid = true; w.hour = 12; w.minute = 34; w.second = 20; w.weekday = 2; w.day = 22; w.month = 12;
  w.lookX = 0.3f; w.lookY = 0.5f;
  render("watch", [&](Pen<Strip>& p) { drawWatch(p, k, w); });
  render("phone_code", [&](Pen<Strip>& p) { drawPhoneCode(p, k, "1020", false, false); });
  render("phone_code_wrong", [&](Pen<Strip>& p) { drawPhoneCode(p, k, "1020", true, false); });
  { WatchView w; render("watch_unset", [&](Pen<Strip>& p) { drawWatch(p, k, w); }); }

  // Music screen: a made-up gradient "cover", and one without a cover
  {
    // a light, busy made-up cover: the text and buttons must still read on it
    static uint16_t art[COVER_N * COVER_N];
    for (int y = 0; y < COVER_N; y++)
      for (int x = 0; x < COVER_N; x++) {
        int band = ((x / 40) + (y / 40)) & 1;
        art[y * COVER_N + x] = band ? rgb(250, 230, 120 + y / 4) : rgb(120 + x / 4, 200, 240);
      }
    MusicView mv; mv.title = "Last Christmas (Remastered)"; mv.artist = "Wham!"; mv.playing = true; mv.art = art;
    render("music", [&](Pen<Strip>& p) { drawMusic(p, k, mv); });
    mv.buttons = 0.5f;
    render("music_fading", [&](Pen<Strip>& p) { drawMusic(p, k, mv); });   // from the kept copy
    mv.buttons = 0.f;
    render("music_nobuttons", [&](Pen<Strip>& p) { drawMusic(p, k, mv); });
    mv.turning = true; mv.angle = 0.6f; mv.buttons = 1.f;
    render("music_turning", [&](Pen<Strip>& p) { drawMusic(p, k, mv); });
    mv.buttons = 0.5f; mv.angle = 0.f;
    render("music_turning_fading", [&](Pen<Strip>& p) { drawMusic(p, k, mv); });
    mv.turning = false; mv.buttons = 1.f;
    MusicView m2; m2.title = "A very long song title that does not fit on one line"; m2.artist = "Some Artist";
    m2.linked = false; m2.pressed = -1;
    render("music_nocover", [&](Pen<Strip>& p) { drawMusic(p, k, m2); });
  }

  // Photo screen: a test picture (sky above, a red arrow pointing up), still and turned
  {
    static uint16_t ph[PHOTO_N * PHOTO_N];
    for (int y = 0; y < PHOTO_N; y++)
      for (int x = 0; x < PHOTO_N; x++) {
        bool arrow = (y > 80 && y < 380 && fabsf(x - 232.f) < 30) ||
                     (y > 40 && y < 160 && fabsf(x - 232.f) < (y - 40) * 0.9f);
        ph[y * PHOTO_N + x] = arrow ? rgb(230, 30, 40) : y < 232 ? rgb(90 + x / 5, 150, 230) : rgb(40, 120 + x / 6, 50);
      }
    PhotoView pv; pv.img = ph;
    render("photo", [&](Pen<Strip>& p) { drawPhoto(p, k, pv); });
    pv.angle = 0.6f;
    render("photo_turned", [&](Pen<Strip>& p) { drawPhoto(p, k, pv); });
    PhotoView none;
    render("photo_none", [&](Pen<Strip>& p) { drawPhoto(p, k, none); });
  }
}

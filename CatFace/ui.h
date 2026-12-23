// ui.h - Orbit's other screens: the swipe-down menu, Settings, Website (QR code),
// Battery and the watch, plus text drawing. Same style as the cat: red, black
// and white, tilted "cut-out" letters and cards.
//
// Pure C++ like face.h, so tools/preview_cat.cpp can render every screen on a PC.
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "face.h"
#include "fonts.h"

namespace cat {

// ---- Text -------------------------------------------------------------------
inline int textWidth(const Font& f, const char* s) {
  int w = 0;
  for (; *s; s++) {
    uint8_t c = (uint8_t)*s;
    if (c >= f.first && c <= f.last) w += f.glyphs[c - f.first].advance;
  }
  return w;
}

// Draws one character with its top-left pen point at (x, y). Returns the advance.
template <class G>
int drawChar(Pen<G>& p, const Font& f, char ch, float x, float y, uint16_t c) {
  uint8_t code = (uint8_t)ch;
  if (code < f.first || code > f.last) return 0;
  const Glyph& g = f.glyphs[code - f.first];
  if (g.w == 0) return g.advance;
  const float gx = x + g.dx, gy = y + g.dy;
  // Skip glyphs that don't touch this strip.
  float ax, ay, bx, by;
  p.map(gx, gy, ax, ay);
  p.map(gx + g.w, gy + g.h, bx, by);
  if (fmaxf(ay, by) < p.y0 || fminf(ay, by) >= p.y1) return g.advance;
  const int stride = (g.w + 1) / 2;
  const uint8_t* bits = f.bits + g.offset;
  for (int yy = 0; yy < g.h; yy++) {
    for (int xx = 0; xx < g.w; xx++) {
      uint8_t v = bits[yy * stride + xx / 2];
      v = (xx & 1) ? (v & 15) : (v >> 4);
      if (!v) continue;
      float px, py;
      p.map(gx + xx, gy + yy, px, py);
      int ix = (int)px, iy = (int)py;
      if (iy < p.y0 || iy >= p.y1 || ix < 0 || ix >= N) continue;
      p.mix(p.row(iy)[ix], c, v / 15.0f);
    }
  }
  return g.advance;
}

// align: -1 = x is the left edge, 0 = centred on x, +1 = x is the right edge.
// y is the top of the line.
template <class G>
void drawText(Pen<G>& p, const Font& f, const char* s, float x, float y, uint16_t c,
              int align = 0) {
  float w = (float)textWidth(f, s);
  if (align == 0) x -= w / 2;
  else if (align > 0) x -= w;
  for (; *s; s++) x += drawChar(p, f, *s, x, y, c);
}

// Rotated rectangle (a "card"), angle in radians.
template <class G>
void card(Pen<G>& p, float cx, float cy, float w, float h, float ang, uint16_t c) {
  float ca = cosf(ang), sa = sinf(ang), hw = w / 2, hh = h / 2;
  float xs[4], ys[4];
  const float lx[4] = {-hw, hw, hw, -hw}, ly[4] = {-hh, -hh, hh, hh};
  for (int i = 0; i < 4; i++) {
    xs[i] = cx + lx[i] * ca - ly[i] * sa;
    ys[i] = cy + lx[i] * sa + ly[i] * ca;
  }
  p.quad(xs[0], ys[0], xs[1], ys[1], xs[2], ys[2], xs[3], ys[3], c);
}

// Small repeatable "random" numbers from a seed, so letters don't jitter per frame.
inline float hashf(uint32_t n) {
  n = (n ^ 61) ^ (n >> 16); n *= 9; n ^= n >> 4; n *= 0x27d4eb2d; n ^= n >> 15;
  return (n & 0xFFFF) / 65535.0f;
}

// Cut-out letters: every letter on its own slightly tilted block, with
// alternating colours, like a ransom note.
template <class G>
void ransom(Pen<G>& p, const Font& f, const char* s, float cx, float y, const Colors& k,
            uint32_t seed = 1, float pad = 7) {
  float total = 0;
  for (const char* q = s; *q; q++) {
    char one[2] = {*q, 0};
    total += textWidth(f, one) + pad * 1.2f;
  }
  float x = cx - total / 2;
  const float h = f.ascent * 0.78f + pad * 2;
  int i = 0;
  for (const char* q = s; *q; q++, i++) {
    char one[2] = {*q, 0};
    float w = (float)textWidth(f, one);
    if (*q != ' ') {
      const int style = (int)(hashf(seed * 31 + i) * 3);   // 0 white, 1 red, 2 black
      uint16_t box = style == 0 ? k.white : style == 1 ? k.red : k.bg;
      uint16_t ink = style == 0 ? k.bg : k.white;
      float ang = (hashf(seed * 77 + i) - 0.5f) * 0.32f;
      float jy = (hashf(seed * 13 + i) - 0.5f) * 8;
      float bx = x + w / 2 + pad * 0.6f, by = y + h / 2 + jy;
      if (style == 2) card(p, bx, by, w + pad * 2 + 4, h + 4, ang, k.white);   // thin outline
      card(p, bx, by, w + pad * 2, h, ang, box);
      drawChar(p, f, *q, x + pad * 0.6f, by - h / 2 + pad - f.ascent * 0.2f, ink);
    }
    x += w + pad * 1.2f;
  }
}

template <class G>
void slash(Pen<G>& p, float t, const Colors& k) {
  if (t < 0 || t > 1) return;
  float X = -260 + t * (N + 520);
  const float lean = 120, half = 52;
  p.quad(X - half + lean, -10, X + half + lean, -10, X + half - lean, N + 10, X - half - lean,
         N + 10, k.red);
  p.quad(X + half + lean, -10, X + half + 16 + lean, -10, X + half + 16 - lean, N + 10,
         X + half - lean, N + 10, k.white);
}

// ---- Icons ------------------------------------------------------------------
template <class G>
void iconGear(Pen<G>& p, float x, float y, float r, uint16_t c, uint16_t hole) {
  for (int i = 0; i < 8; i++) {
    float a = i * PI_F / 4;
    card(p, x + cosf(a) * r * 0.95f, y + sinf(a) * r * 0.95f, r * 0.42f, r * 0.5f, a + PI_F / 2, c);
  }
  p.circle(x, y, r * 0.82f, c);
  p.circle(x, y, r * 0.34f, hole);
}

template <class G>
void iconQr(Pen<G>& p, float x, float y, float s, uint16_t c, uint16_t bg) {
  const float m = s / 7;   // 7 x 7 grid
  auto qrCell = [&](float gx, float gy, float n, uint16_t col) {
    float x0 = x - s / 2 + gx * m, y0 = y - s / 2 + gy * m;
    p.quad(x0, y0, x0 + n * m, y0, x0 + n * m, y0 + n * m, x0, y0 + n * m, col);
  };
  const int fx[3] = {0, 4, 0}, fy[3] = {0, 0, 4};
  for (int i = 0; i < 3; i++) {
    qrCell(fx[i], fy[i], 3, c); qrCell(fx[i] + 0.5f, fy[i] + 0.5f, 2, bg); qrCell(fx[i] + 1, fy[i] + 1, 1, c);
  }
  qrCell(4, 4, 1, c); qrCell(6, 4, 1, c); qrCell(5, 5, 1, c); qrCell(4, 6, 1, c); qrCell(6, 6, 1, c);
}

// Horizontal battery, level 0..1.
template <class G>
void iconBattery(Pen<G>& p, float x, float y, float w, float h, float level, uint16_t outline,
                 uint16_t fill, uint16_t bg) {
  const float t = fmaxf(3.f, h * 0.11f);
  p.quad(x - w / 2, y - h / 2, x + w / 2, y - h / 2, x + w / 2, y + h / 2, x - w / 2, y + h / 2,
         outline);
  p.quad(x - w / 2 + t, y - h / 2 + t, x + w / 2 - t, y - h / 2 + t, x + w / 2 - t,
         y + h / 2 - t, x - w / 2 + t, y + h / 2 - t, bg);
  p.quad(x + w / 2, y - h * 0.22f, x + w / 2 + t * 1.6f, y - h * 0.22f, x + w / 2 + t * 1.6f,
         y + h * 0.22f, x + w / 2, y + h * 0.22f, outline);
  level = fmaxf(0.f, fminf(1.f, level));
  const float in = t * 1.9f, fw = (w - 2 * in) * level;
  if (fw > 1)
    p.quad(x - w / 2 + in, y - h / 2 + in, x - w / 2 + in + fw, y - h / 2 + in,
           x - w / 2 + in + fw, y + h / 2 - in, x - w / 2 + in, y + h / 2 - in, fill);
}

template <class G>
void iconBolt(Pen<G>& p, float x, float y, float s, uint16_t c) {
  p.tri(x + 0.15f * s, y - s, x - 0.55f * s, y + 0.15f * s, x + 0.05f * s, y + 0.1f * s, c);
  p.tri(x - 0.15f * s, y + s, x + 0.55f * s, y - 0.15f * s, x - 0.05f * s, y - 0.1f * s, c);
}

// ---- Screens ----------------------------------------------------------------
struct BatteryInfo {
  int percent = -1;        // -1 = unknown / no battery
  bool charging = false, usb = false;
  int millivolts = 0;
  int fullInMin = -1;      // while charging: minutes until 100 %, -1 = not known yet
};

struct Settings {
  int brightness = 3;      // index into BRIGHTNESS_LEVELS
  int sleep = 1;           // index into SLEEP_OPTIONS (1 = 2 min, saves battery)
  bool hearing = true;
};
static const uint8_t BRIGHTNESS_LEVELS[5] = {40, 90, 140, 200, 255};
static const uint16_t SLEEP_OPTIONS[6] = {60, 120, 300, 600, 1800, 0};   // seconds, 0 = never
inline void sleepLabel(int i, char* out) {
  uint16_t s = SLEEP_OPTIONS[i];
  if (!s) strcpy(out, "NEVER");
  else snprintf(out, 12, "%d MIN", s / 60);
}

// Menu: three cards. Tap areas: see menuHit().
constexpr float MENU_Y = 238, MENU_DX = 142, MENU_W = 122, MENU_H = 172;
inline int menuHit(float x, float y) {   // 0 settings, 1 website, 2 battery, -1 none
  if (fabsf(y - MENU_Y) > MENU_H / 2 + 12) return -1;
  for (int i = 0; i < 3; i++)
    if (fabsf(x - (CX + (i - 1) * MENU_DX)) < MENU_W / 2 + 8) return i;
  return -1;
}

template <class G>
void drawMenu(Pen<G>& p, const Colors& k, const BatteryInfo& b, float appear, int pressed) {
  ransom(p, ANTON_MID, "MENU", CX, 44, k, 3);
  const float drop = (1 - appear) * -240;
  const float ang[3] = {-0.07f, 0.04f, -0.05f};
  const char* names[3] = {"Settings", "Website", "Battery"};
  for (int i = 0; i < 3; i++) {
    const float x = CX + (i - 1) * MENU_DX, y = MENU_Y + drop * (1 + i * 0.25f);
    const bool hot = pressed == i;
    const uint16_t face = (i == 1) != hot ? k.white : k.red;
    const uint16_t ink = (i == 1) != hot ? k.bg : k.white;
    card(p, x + 7, y + 9, MENU_W, MENU_H, ang[i], k.darkRed);   // shadow
    card(p, x, y, MENU_W, MENU_H, ang[i], face);
    if (i == 0) iconGear(p, x, y - 22, 34, ink, face);
    if (i == 1) iconQr(p, x, y - 22, 64, ink, face);
    if (i == 2) {
      float lvl = b.percent < 0 ? 0 : b.percent / 100.f;
      iconBattery(p, x - 3, y - 22, 68, 36, lvl, ink, b.percent >= 0 && b.percent <= 15 ? k.red : ink,
                  face);
    }
    drawText(p, LABEL, names[i], x, y + 34, ink);
  }
  drawText(p, LABEL, "swipe up to go back", CX, 398, k.whisker);
}

// Settings rows. Hit areas: see settingsHit().
constexpr float SET_ROW_Y[3] = {124, 228, 332};   // label tops
constexpr float SET_BTN_DX = 122, SET_BTN_R = 30;
// Returns 0 = brightness -, 1 = brightness +, 2 = sleep -, 3 = sleep +, 4 = hearing toggle.
inline int settingsHit(float x, float y) {
  for (int r = 0; r < 3; r++) {
    float cy = SET_ROW_Y[r] + 58;
    if (fabsf(y - cy) > 44) continue;
    if (r == 2) return fabsf(x - CX) < 110 ? 4 : -1;
    if (fabsf(x - (CX - SET_BTN_DX)) < 54) return r * 2;
    if (fabsf(x - (CX + SET_BTN_DX)) < 54) return r * 2 + 1;
  }
  return -1;
}

template <class G>
void roundButton(Pen<G>& p, float x, float y, bool plus, bool hot, const Colors& k) {
  p.circle(x, y, SET_BTN_R, hot ? k.white : k.red);
  uint16_t ink = hot ? k.red : k.white;
  p.line(x - 13, y, x + 13, y, 7, ink);
  if (plus) p.line(x, y - 13, x, y + 13, 7, ink);
}

template <class G>
void drawSettings(Pen<G>& p, const Colors& k, const Settings& s, int pressed) {
  ransom(p, ANTON_MID, "SETTINGS", CX, 40, k, 5, 5);
  const char* labels[3] = {"Brightness", "Sleep after", "Hearing"};
  for (int r = 0; r < 3; r++) drawText(p, LABEL, labels[r], CX, SET_ROW_Y[r], k.whisker);

  // Brightness: five bars
  float cy = SET_ROW_Y[0] + 58;
  roundButton(p, CX - SET_BTN_DX, cy, false, pressed == 0, k);
  roundButton(p, CX + SET_BTN_DX, cy, true, pressed == 1, k);
  for (int i = 0; i < 5; i++) {
    float h = 14 + i * 7, x = CX - 52 + i * 26;
    uint16_t c = i <= s.brightness ? k.white : k.darkRed;
    p.quad(x - 8, cy + 20 - h, x + 8, cy + 20 - h, x + 8, cy + 20, x - 8, cy + 20, c);
  }
  // Sleep timer
  cy = SET_ROW_Y[1] + 58;
  roundButton(p, CX - SET_BTN_DX, cy, false, pressed == 2, k);
  roundButton(p, CX + SET_BTN_DX, cy, true, pressed == 3, k);
  char buf[12];
  sleepLabel(s.sleep, buf);
  drawText(p, ANTON_MID, buf, CX, cy - 30, k.white);
  // Hearing toggle
  cy = SET_ROW_Y[2] + 58;
  const float w = 128, h = 54, kx = s.hearing ? CX + w / 2 - h / 2 : CX - w / 2 + h / 2;
  uint16_t pill = s.hearing ? k.red : k.darkRed;
  p.line(CX - w / 2 + h / 2, cy, CX + w / 2 - h / 2, cy, h, pressed == 4 ? k.white : pill);
  p.circle(kx, cy, h / 2 - 6, k.white);
  drawText(p, LABEL, s.hearing ? "ON" : "OFF", s.hearing ? CX - 22 : CX + 22, cy - 15,
           s.hearing ? k.white : k.whisker);
}

// Website page: QR code in a white box.
struct QrView {
  const uint8_t* qr = nullptr;   // orbitqr buffer, or nullptr
  int size = 0;                  // modules per side
  bool (*module)(const uint8_t*, int, int) = nullptr;
  int step = 0;                  // 0 = join Wi-Fi, 1 = open the page
  bool wifiOn = false;
  int phones = 0;
};

template <class G>
void drawWebsite(Pen<G>& p, const Colors& k, const QrView& q) {
  ransom(p, ANTON_MID, "WEBSITE", CX, 36, k, 9, 5);
  const float box = 214, top = 128;
  card(p, CX + 8, top + box / 2 + 9, box, box, 0, k.darkRed);
  p.quad(CX - box / 2, top, CX + box / 2, top, CX + box / 2, top + box, CX - box / 2, top + box,
         k.white);
  if (q.qr && q.size > 0) {
    const float m = floorf((box - 20) / q.size);
    const float x0 = CX - m * q.size / 2, y0 = top + box / 2 - m * q.size / 2;
    // Only modules in this strip's rows (the face is upright here, rotation 0..3 still works).
    for (int yy = 0; yy < q.size; yy++)
      for (int xx = 0; xx < q.size; xx++)
        if (q.module(q.qr, xx, yy)) {
          float a = x0 + xx * m, b = y0 + yy * m;
          p.quad(a, b, a + m, b, a + m, b + m, a, b + m, k.bg);
        }
  }
  const char* line1 = q.step == 0 ? "1. Scan: join Orbit's Wi-Fi" : "2. Scan: open the page";
  drawText(p, LABEL, line1, CX, top + box + 14, k.white);
  drawText(p, LABEL, q.step == 0 ? "tap the code for step 2" : "tap the code for step 1", CX,
           top + box + 44, k.whisker);
  char st[40];
  if (!q.wifiOn) snprintf(st, sizeof st, "Wi-Fi starting...");
  else if (q.phones) snprintf(st, sizeof st, "Wi-Fi on, %d phone%s", q.phones, q.phones > 1 ? "s" : "");
  else snprintf(st, sizeof st, "Wi-Fi on");
  drawText(p, LABEL, st, CX, 94, q.wifiOn ? k.red : k.whisker);
}

template <class G>
void drawBattery(Pen<G>& p, const Colors& k, const BatteryInfo& b, float time) {
  ransom(p, ANTON_MID, "BATTERY", CX, 36, k, 4, 5);
  const bool low = b.percent >= 0 && b.percent <= 15 && !b.usb;
  char buf[16];
  if (b.percent < 0) strcpy(buf, "--");
  else snprintf(buf, sizeof buf, "%d", b.percent);
  const float tw = (float)textWidth(ANTON_BIG, buf), pw = (float)textWidth(ANTON_MID, "%");
  const float x = CX - (tw + pw + 6) / 2;
  const uint16_t col = low ? k.red : k.white;
  drawText(p, ANTON_BIG, buf, x + 5, 103 + 5, k.darkRed, -1);   // shadow
  drawText(p, ANTON_BIG, buf, x, 103, col, -1);
  drawText(p, ANTON_MID, "%", x + tw + 6, 103 + 66, col, -1);

  float lvl = b.percent < 0 ? 0 : b.percent / 100.f;
  uint16_t fill = low ? (sinf(time * 6) > 0 ? k.red : k.darkRed) : k.white;
  iconBattery(p, CX, 318, 170, 72, lvl, k.white, fill, k.bg);
  if (b.charging) iconBolt(p, CX, 318, 26, k.red);

  char line[32];
  const char* st = b.percent < 0 ? "No battery found"
                   : b.charging  ? "Charging"
                   : b.usb       ? "Plugged in, full"
                   : low         ? "Low battery, charge me!"
                                 : "On battery";
  if (b.charging && b.percent >= 0) {
    if (b.fullInMin < 0) st = "Charging, timing it...";
    else if (b.fullInMin < 60) { snprintf(line, sizeof line, "Full in %d min", max(1, b.fullInMin)); st = line; }
    else { snprintf(line, sizeof line, "Full in %d h %d min", b.fullInMin / 60, b.fullInMin % 60); st = line; }
  }
  drawText(p, LABEL, st, CX, 372, low ? k.red : k.white);
}

// Watch: big cut-out time over a red slash, little cat eyes on top.
struct WatchView {
  bool valid = false;
  int hour = 0, minute = 0, second = 0, weekday = 0, day = 1, month = 1;
  float lookX = 0, lookY = 0, time = 0;
  float lid = 0;
};

template <class G>
void drawWatch(Pen<G>& p, const Colors& k, const WatchView& w) {
  // red band behind the digits
  const float ang = -0.2f;
  card(p, CX, 236, 560, 150, ang, k.red);
  card(p, CX, 236 + 86, 560, 10, ang, k.white);

  // second hand: a red dot running round the rim, white ticks every 5 s
  for (int i = 0; i < 12; i++) {
    float a = i * PI_F / 6 - PI_F / 2;
    p.line(CX + 212 * cosf(a), CX + 212 * sinf(a), CX + 224 * cosf(a), CX + 224 * sinf(a), 4,
           k.whisker);
  }
  float sa = (w.second / 60.f) * 2 * PI_F - PI_F / 2;
  p.circle(CX + 218 * cosf(sa), CX + 218 * sinf(sa), 9, k.white);

  char hh[4], mm[4];
  if (w.valid) { snprintf(hh, 4, "%02d", w.hour % 100); snprintf(mm, 4, "%02d", w.minute % 100); }
  else { strcpy(hh, "--"); strcpy(mm, "--"); }
  char t[6];
  snprintf(t, sizeof t, "%s:%s", hh, mm);
  // Each digit on its own tilted block (white / black with a white edge); the colon blinks.
  const float gap = 10, pad = 16, bh = 118;
  float total = 0;
  for (int i = 0; t[i]; i++) {
    char one[2] = {t[i], 0};
    total += textWidth(ANTON_BIG, one) + (t[i] == ':' ? gap : pad + gap);
  }
  float x = CX - (total - gap) / 2;
  const float midY = 232, y = midY - ANTON_BIG.lineHeight / 2.f + 4;
  for (int i = 0; t[i]; i++) {
    char one[2] = {t[i], 0};
    float cw = (float)textWidth(ANTON_BIG, one);
    if (t[i] == ':') {
      if (!w.valid || w.second % 2 == 0) drawText(p, ANTON_BIG, one, x + cw / 2, y, k.white);
      x += cw + gap;
      continue;
    }
    const bool white = (i % 3) != 1;
    float tilt = (hashf(i * 7 + 3) - 0.5f) * 0.2f;
    float bx = x + (cw + pad) / 2;
    card(p, bx + 6, midY + 7, cw + pad, bh, tilt, k.bg);                 // shadow
    card(p, bx, midY, cw + pad, bh, tilt, k.white);
    if (!white) card(p, bx, midY, cw + pad - 8, bh - 8, tilt, k.bg);
    drawText(p, ANTON_BIG, one, bx, y, white ? k.bg : k.white);
    x += cw + pad + gap;
  }

  // Date
  static const char* WD[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  static const char* MO[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                               "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  char date[20];
  if (w.valid)
    snprintf(date, sizeof date, "%s %d %s", WD[w.weekday % 7], w.day, MO[(w.month + 11) % 12]);
  else
    strcpy(date, "SET ME");
  ransom(p, ANTON_MID, date, CX, 336, k, 11 + w.day, 4);
  if (!w.valid) drawText(p, LABEL, "open the Orbit app", CX, 398, k.whisker);

  // Little cat eyes peeking over the time
  for (int side = -1; side <= 1; side += 2) {
    float ex = CX + side * 46, ey = 104;
    p.ellipse(ex, ey, 24, 26, k.white);
    p.circle(ex + w.lookX * 7, ey + w.lookY * 7, 16, k.red);
    p.ellipse(ex + w.lookX * 7, ey + w.lookY * 7, 5, 12, k.pupil);
    p.circle(ex + w.lookX * 7 - 6, ey + w.lookY * 7 - 7, 4, k.white);
    if (w.lid > 0.02f) {
      float ly = ey - 26 + 52 * w.lid;
      p.quad(ex - 28, ey - 30, ex + 28, ey - 30, ex + 28, ly, ex - 28, ly, k.bg);
    }
  }
}

// A phone wants to connect: show the code to type in the app, big.
// wrong = the last code typed was wrong; wait = too many tries, wait a bit.
template <class G>
void drawPhoneCode(Pen<G>& p, const Colors& k, const char* code, bool wrong, bool wait) {
  ransom(p, ANTON_MID, "PHONE", CX, 40, k, 21, 5);
  drawText(p, LABEL, "Type this code in the app:", CX, 128, k.white);
  card(p, CX + 8, 252, 330, 140, -0.06f, k.darkRed);
  card(p, CX, 244, 330, 140, -0.06f, k.white);
  const float y = 244 - ANTON_BIG.lineHeight / 2.f + 4;
  drawText(p, ANTON_BIG, code, CX, y, k.bg);
  const char* hint = wait  ? "Too many tries. Wait a moment."
                     : wrong ? "Not quite. Try again!"
                             : "Then you are friends!";
  drawText(p, LABEL, hint, CX, 352, wrong || wait ? k.red : k.whisker);
}

// Low-battery badge on the cat's forehead, pulsing.
template <class G>
void drawLowBatteryBadge(Pen<G>& p, const Colors& k, float time) {
  float pulse = 0.5f + 0.5f * sinf(time * 5);
  uint16_t c = pulse > 0.5f ? k.red : k.darkRed;
  float s = 1 + 0.12f * pulse;
  iconBattery(p, CX, 74, 64 * s, 30 * s, 0.12f, c, c, k.bg);
}

// Wireless update in progress (or just finished / failed). pct 0..100.
// state: 1 = receiving, 2 = done (restarting), -1 = failed.
template <class G>
void drawUpdating(Pen<G>& p, const Colors& k, int pct, int state, float time) {
  ransom(p, ANTON_MID, "UPDATE", CX, 40, k, 21, 5);
  const char* line1 = state == 2 ? "New version is in!" : state < 0 ? "Update stopped." : "Getting a new version...";
  const char* line2 = state == 2 ? "Restarting..." : state < 0 ? "Nothing changed. Try again." : "Keep the phone close by.";
  drawText(p, LABEL, line1, CX, 128, k.white);
  char t[8];
  snprintf(t, sizeof t, "%d%%", pct);
  card(p, CX + 8, 238, 250, 110, -0.06f, k.darkRed);
  card(p, CX, 230, 250, 110, -0.06f, k.white);
  drawText(p, ANTON_MID, state < 0 ? "OOPS" : t, CX, 230 - ANTON_MID.lineHeight / 2.f + 4, k.bg);
  // progress bar
  const float bw = 300, bx = CX - bw / 2, by = 318;
  card(p, CX, by, bw + 8, 26, 0, k.darkRed);
  float w = bw * fminf(1.f, fmaxf(0.f, pct / 100.f));
  if (w > 2) card(p, bx + w / 2, by, w, 18, 0, state < 0 ? k.darkRed : k.red);
  drawText(p, LABEL, line2, CX, 352, state < 0 ? k.red : k.whisker);
  (void)time;
}

}  // namespace cat

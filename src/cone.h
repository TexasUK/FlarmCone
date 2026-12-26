// Renders the shaded cone once at start-up into PSRAM, so each frame only copies it.
#pragma once
#include <Arduino.h>
#include <lvgl.h>

static const int SZ = 466;
static const float CC = 232.5f, CONE_R = 170, CONE_DEG = 60;

// Angle off the nose -> pixels from the centre. The exponent gives the depth effect.
static inline float ringR(float deg) { return CONE_R * powf(min(deg / CONE_DEG, 1.0f), 1.3f); }

struct Rgb { float r, g, b; };
static inline Rgb hex(uint32_t h) { return {(float)(h >> 16 & 255), (float)(h >> 8 & 255), (float)(h & 255)}; }
static inline Rgb mix(Rgb a, Rgb b, float t) {
  t = constrain(t, 0.0f, 1.0f);
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
static inline float cover(float distFromEdge) { return constrain(distFromEdge + 0.5f, 0.0f, 1.0f); }

static void put565(uint16_t *px, int x, int y, Rgb c) {
  static const uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
  float d = BAYER[(y & 3) * 4 + (x & 3)] / 16.0f;         // dithering hides RGB565 banding
  int R = min(31, (int)(c.r * 31 / 255 + d)), G = min(63, (int)(c.g * 63 / 255 + d)), B = min(31, (int)(c.b * 31 / 255 + d));
  uint16_t v = R << 11 | G << 5 | B;
  px[y * SZ + x] = v >> 8 | v << 8;                       // matches LV_COLOR_16_SWAP=1
}
static void describe(lv_img_dsc_t &img, const uint16_t *px) {
  img.header.always_zero = 0;
  img.header.w = SZ;
  img.header.h = SZ;
  img.header.cf = LV_IMG_CF_TRUE_COLOR;
  img.data_size = SZ * SZ * 2;
  img.data = (const uint8_t *)px;
}

// Background of the compass screen: a drum seen from the front, lit in the middle.
static const float DRUM_R = 218, DRUM_TOP = 160, DRUM_BOTTOM = 270;
static bool renderDrum(lv_img_dsc_t &img) {
  uint16_t *px = (uint16_t *)ps_malloc(SZ * SZ * 2);
  if (!px) return false;
  const Rgb black = {0, 0, 0}, dark = hex(0x07161e), lit = hex(0x2b6d88), hi = hex(0xb5ecff);
  const float mid = (DRUM_TOP + DRUM_BOTTOM) / 2, half = (DRUM_BOTTOM - DRUM_TOP) / 2;
  for (int y = 0; y < SZ; y++) {
    for (int x = 0; x < SZ; x++) {
      Rgb c = black;
      float u = (x - CC) / DRUM_R, dy = fabsf(y - mid);
      if (fabsf(u) < 1 && dy < half + 3) {
        float facing = sqrtf(1 - u * u);                  // 1 in the middle, 0 at the edges
        c = mix(dark, lit, facing * facing);
        c = mix(c, black, 0.45f * powf(min(dy / half, 1.0f), 3));
        c = mix(c, hi, cover(1.8f - fabsf(dy - half)) * (0.15f + 0.85f * facing));
        c = mix(black, c, min(1.0f, facing * 2.5f));
      }
      put565(px, x, y, c);
    }
  }
  describe(img, px);
  return true;
}

static bool renderCone(lv_img_dsc_t &img, float strength) {
  uint16_t *px = (uint16_t *)ps_malloc(SZ * SZ * 2);
  if (!px) return false;
  const float rs[5] = {ringR(60), ringR(45), ringR(30), ringR(15), 0};
  const float rw[4] = {5, 3.6f, 2.6f, 1.8f};
  const Rgb lit[4] = {hex(0x3f93b3), hex(0x2b6d88), hex(0x1a465a), hex(0x071c26)};
  const Rgb dark[4] = {hex(0x0d2a38), hex(0x0a202b), hex(0x07161e), hex(0x030c11)};
  const Rgb black = {0, 0, 0}, spoke = hex(0x5fb4d4), tick = hex(0x7f959e), hi = hex(0xb5ecff), lo = hex(0x2f7896);

  for (int y = 0; y < SZ; y++) {
    for (int x = 0; x < SZ; x++) {
      float dx = x - CC, dy = y - CC, r = sqrtf(dx * dx + dy * dy);
      Rgb c = black;
      if (r < CONE_R + 28) {
        float a = atan2f(dy, dx) * RAD_TO_DEG;
        float off = fabsf(a - 30 * roundf(a / 30));       // degrees to the nearest clock line
        float fromLine = r * sinf(off * DEG_TO_RAD);      // the same in pixels
        if (r <= CONE_R + 3) {
          int i = r > rs[1] ? 0 : r > rs[2] ? 1 : r > rs[3] ? 2 : 3;
          float turn = fabsf(a + 135);                    // light falls on the lower right
          if (turn > 180) turn = 360 - turn;
          c = mix(dark[i], lit[i], turn / 180);
          float u = (r - rs[i + 1]) / (rs[i] - rs[i + 1]);  // each section darkens with depth
          float shade = u < 0.75f ? 0.8f - 0.67f * u / 0.75f : 0.13f * max(0.0f, 1 - u) / 0.25f;
          c = mix(c, black, shade);
          if (r > rs[3]) c = mix(c, spoke, cover(1 - fromLine) * 0.67f * r / CONE_R);
          Rgb rim = mix(hi, lo, 0.5f + (dx + dy) / (2.83f * CONE_R));
          for (int k = 0; k < 4; k++) c = mix(c, rim, cover(rw[k] / 2 - fabsf(r - rs[k])));
          c = mix(black, c, strength * cover(CONE_R + 2.5f - r));
        }
        int clk = ((int)roundf(a / 30) + 12) % 12;
        bool major = clk % 3 == 0;
        float r1 = CONE_R + (major ? 24 : 19);
        c = mix(c, tick, cover((major ? 2.5f : 1.5f) - fromLine) * cover(r - (CONE_R + 11)) * cover(r1 - r));
      }
      put565(px, x, y, c);
    }
  }
  describe(img, px);
  return true;
}

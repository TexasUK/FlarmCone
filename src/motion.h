// Predicts movement between FLARM's once-a-second updates. For drawing only: alarm levels are never predicted.
#pragma once
#include <Arduino.h>

static const float TAU = 0.15f;       // smoothing time, seconds
static const float MAX_AHEAD = 1.5f;  // stop predicting if updates stop
static inline float wrap180(float a) { return remainderf(a, 360); }

// Position relative to own aircraft: north, east, height in metres.
struct Motion {
  float p[3], v[3], s[3];  // last report, estimated speed, position to draw
  uint32_t at = 0;
  int count = 0;

  void reset() { count = 0; }
  void report(float n, float e, float h) {
    const float q[3] = {n, e, h};
    uint32_t now = millis();
    float dt = (now - at) / 1000.0f;
    if (count && dt > 4) count = 0;
    for (int i = 0; i < 3; i++) {
      if (!count) { s[i] = q[i]; v[i] = 0; }
      else if (dt > 0.2f) {
        float nv = (q[i] - p[i]) / dt;
        v[i] = count == 1 ? nv : v[i] + (nv - v[i]) * 0.7f;
      }
      p[i] = q[i];
    }
    if (!count || dt > 0.2f) count++;
    at = now;
  }
  void step(float k) {
    if (!count) return;
    // Aiming TAU further ahead cancels the delay that the smoothing itself adds.
    float ahead = min((millis() - at) / 1000.0f, MAX_AHEAD) + TAU;
    for (int i = 0; i < 3; i++) s[i] += (p[i] + v[i] * ahead - s[i]) * k;
  }
  float dist() const { return hypotf(s[0], s[1]); }
  float bearing() const { return atan2f(s[1], s[0]) * RAD_TO_DEG; }
};

// Own ground track, predicted from the turn rate.
struct TrackMotion {
  float raw = 0, rate = 0, shown = 0;
  uint32_t at = 0;
  bool seen = false;

  bool ok() const { return seen && millis() - at <= 5000; }
  void report(float t) {
    uint32_t now = millis();
    float dt = (now - at) / 1000.0f;
    if (!ok()) { shown = t; rate = 0; }
    else if (dt > 0.2f) rate = constrain(wrap180(t - raw) / dt, -45.0f, 45.0f);
    raw = t;
    at = now;
    seen = true;
  }
  void step(float k) {
    float ahead = min((millis() - at) / 1000.0f, MAX_AHEAD) + TAU;
    shown = wrap180(shown + wrap180(raw + rate * ahead - shown) * k);
  }
};

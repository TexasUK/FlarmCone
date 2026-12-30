// Nearby aircraft from PFLAA, kept north-referenced and turned to the own track only for display.
#pragma once
#include <Arduino.h>
#include "flarm.h"
#include "motion.h"

struct Aircraft {
  bool used = false;
  char id[12];
  Motion m;
};

class Traffic {
 public:
  static const int MAX = 16;
  static const uint32_t KEEP_MS = 5000;  // FLARM may skip an aircraft for a few seconds
  Aircraft list[MAX];
  TrackMotion track;  // without a recent own track the direction is unknown, so nothing may be drawn

  void report(const Pflaa &p) {
    if (!p.hasPos) return;     // no direction to show
    uint32_t now = millis();
    Aircraft *slot = nullptr, *far = nullptr;
    for (auto &a : list) {
      if (a.used && now - a.m.at > KEEP_MS) a.used = false;
      if (a.used && !strcmp(a.id, p.id)) { slot = &a; break; }
      if (!a.used) { if (!slot) slot = &a; }
      else if (!far || a.m.dist() > far->m.dist()) far = &a;
    }
    if (!slot) {               // full: keep the nearest
      if (far->m.dist() < hypotf(p.north, p.east)) return;
      slot = far;
    }
    if (!slot->used || strcmp(slot->id, p.id)) {
      slot->m.reset();
      strlcpy(slot->id, p.id, sizeof(slot->id));
      slot->used = true;
    }
    slot->m.report(p.north, p.east, p.vert);
  }
  void step(float k) {
    track.step(k);
    for (auto &a : list) {
      if (!a.used) continue;
      if (millis() - a.m.at > KEEP_MS) { a.used = false; continue; }
      a.m.step(k);
    }
  }
  bool has(const char *id) const {
    for (auto &a : list) if (a.used && !strcmp(a.id, id)) return true;
    return false;
  }
  // Is this PFLAU target already in the list? Normally the ID tells. But SoftRF gives an aircraft in
  // stealth mode a different made-up ID (FFFFFx) in PFLAU and PFLAA, and older FLARMs send no ID in
  // PFLAU. Those are compared by place: drawn this close together they would overlap anyway.
  bool lists(const char *id, const Motion &m) const {
    if (*id && strncmp(id, "FFFFF", 5)) return has(id);
    for (auto &a : list)
      if (a.used && (!*id || !strncmp(a.id, "FFFFF", 5)) && fabsf(a.m.s[2] - m.s[2]) < 50 &&
          hypotf(a.m.s[0] - m.s[0], a.m.s[1] - m.s[1]) < 100 + 0.05f * m.dist()) return true;
    return false;
  }
  float bearing(const Aircraft &a) const { return wrap180(a.m.bearing() - track.shown); }
  // The nearest aircraft within range, nearest first.
  int nearest(const Aircraft **out, int max, float range) const {
    int c = 0;
    for (auto &a : list) {
      if (!a.used || a.m.dist() > range) continue;
      int i = c < max ? c++ : max;
      for (; i > 0 && out[i - 1]->m.dist() > a.m.dist(); i--) if (i < max) out[i] = out[i - 1];
      if (i < max) out[i] = &a;
    }
    return c;
  }
};

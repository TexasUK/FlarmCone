// Height above the take-off point, like an altimeter set to QFE. Used once for pressure altitude and once for
// GPS altitude: they have different zero points and must never be mixed. Neither is measured from the ground, so the
// ground level is measured while standing still: the average of the last full 20 seconds before moving off.
#pragma once
#include <Arduino.h>

class Ground {
 public:
  static const uint32_t SETTLE_MS = 20000;
  // Call for each altitude in metres. onGround: the sender says it has a fix and is not flying.
  // It is never guessed in the air, so a restart in flight leaves it unknown. After a flight it stays as it was
  // until a restart: SoftRF can report "landed" while hovering in wave, and that must not become the new zero.
  void report(float alt, bool onGround, float kt, uint32_t now) {
    flying = !onGround && kt > 20 ? flying + 1 : 0;
    if (known && flying >= 10) flown = true;   // ten reports in a row, not one bad sentence
    if (flown) return;
    waiting = onGround && kt <= 20;
    heardAt = now;
    if (!onGround || kt > 3) { n = 0; return; }
    if (n && (fabsf(alt - sum / n) > 6 || now - last > 5000)) n = 0;  // still settling, or data was missing
    if (!n) { since = now; sum = 0; }
    sum += alt;
    n++;
    last = now;
    if (now - since < SETTLE_MS) return;
    level = sum / n;
    known = true;
    n = 0;                                 // measure again, so that slow GPS drift before take-off is followed
  }
  void set(float alt) { level = alt; known = true; n = 0; }  // for the demo
  bool ok() const { return known; }
  // Seconds of steady readings still needed. Back to the full time when a reading jumps. -1: not being set.
  int left(uint32_t now) const {
    if (known || !waiting || now - heardAt > 5000) return -1;
    const uint32_t done = n ? now - since : 0;
    return done + 1000 > SETTLE_MS ? 1 : (SETTLE_MS - done + 999) / 1000;
  }
  float above(float alt) const { return alt - level; }

 private:
  float level = 0, sum = 0;
  int n = 0, flying = 0;
  uint32_t since = 0, last = 0, heardAt = 0;
  bool known = false, flown = false, waiting = false;
};

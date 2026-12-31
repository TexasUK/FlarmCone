// Height above the take-off point, like an altimeter set to QFE. GPS altitude is above sea level, so the
// ground level is measured while standing still: the average of the last full 20 seconds before moving off.
#pragma once
#include <Arduino.h>

class Ground {
 public:
  static const uint32_t SETTLE_MS = 20000;
  // Call for each GPS altitude in metres. onGround: the sender says it has a fix and is not flying.
  // It is never guessed in the air, so a restart in flight leaves it unknown. After a flight it stays as it was
  // until a restart: SoftRF can report "landed" while hovering in wave, and that must not become the new zero.
  void report(float alt, bool onGround, float kt, uint32_t now) {
    flying = !onGround && kt > 20 ? flying + 1 : 0;
    if (known && flying >= 10) flown = true;   // ten reports in a row, not one bad sentence
    if (flown) return;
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
  float above(float alt) const { return alt - level; }

 private:
  float level = 0, sum = 0;
  int n = 0, flying = 0;
  uint32_t since = 0, last = 0;
  bool known = false, flown = false;
};

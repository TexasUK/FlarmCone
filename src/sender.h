// Works out which device is sending: SoftRF or a FLARM. Used for wording and for finding the port speed
// faster. It never decides whether data is accepted: both are always read in the same way.
#pragma once
#include <Arduino.h>

class Sender {
 public:
  enum Kind { UNKNOWN, FLARM, SOFTRF };        // same order as the choices of the Input setting
  static const uint32_t FORGET_MS = 5000;      // after a gap this long it may be another device
  static const uint32_t JUDGE_MS = 25000;      // SoftRF names itself every 10 s, so this allows for two

  // Call for every whole sentence. own: one that only SoftRF sends. alarm: PFLAU.
  void heard(bool own, bool alarm, uint32_t now) {
    if (!at || now - at > FORGET_MS) { is = UNKNOWN; since = now; }
    at = now;
    if (own) is = SOFTRF;
    // A FLARM has no sentence of its own that must come, so it is known by the absence of SoftRF's.
    else if (alarm && is == UNKNOWN && now - since > JUDGE_MS) is = FLARM;
  }
  Kind kind() const { return is; }

 private:
  Kind is = UNKNOWN;
  uint32_t at = 0, since = 0;
};

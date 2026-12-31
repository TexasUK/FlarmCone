// Pilot's choices, kept on the board when the power is off.
#pragma once
#include <Arduino.h>
#include <Preferences.h>

struct Choice { const char *key, *label; int count, def; const char *names[7]; };
enum { VOLUME, BRIGHTNESS, SPEED, ALTITUDE, HEIGHT, RANGE, SOURCE, DEMO, CHOICES };

static const Choice CHOICE[CHOICES] = {
    {"volume", "Alarm sound", 4, 2, {"Off", "Low", "Medium", "High"}},
    {"bright", "Brightness", 7, 3, {"Low", "Medium", "High", "Max", "Sun", "Boost", "Both"}},
    {"speed", "Speed", 3, 0, {"kt", "km/h", "mph"}},
    {"alt", "Altitude", 2, 0, {"ft", "m"}},
    {"height", "Target height", 2, 0, {"m", "ft"}},
    {"range", "Traffic range", 3, 1, {"2 km", "5 km", "10 km"}},
    {"source", "Input", 3, 0, {"Auto", "FLARM", "SoftRF"}},
    {"demo", "Demo", 2, 0, {"On", "Off"}},
};

class Settings {
 public:
  int v[CHOICES];
  bool qfe = false;           // compass screen: height above take-off, not altitude. Tapped there, so not a tile
  void load() {
    bool open = store.begin("flarmcone", false);
    for (int i = 0; i < CHOICES; i++) {
      v[i] = open ? store.getUChar(CHOICE[i].key, CHOICE[i].def) : CHOICE[i].def;
      if (v[i] >= CHOICE[i].count) v[i] = CHOICE[i].def;
    }
    qfe = open && store.getBool("qfe", false);
    endBoost();                // never start in it
  }
  void toggleQfe() { qfe = !qfe; store.putBool("qfe", qfe); }
  bool next(int i) {  // returns false if it could not be saved
    v[i] = (v[i] + 1) % CHOICE[i].count;
    return store.putUChar(CHOICE[i].key, v[i]) == 1;
  }
  const char *name(int i) const { return CHOICE[i].names[v[i]]; }
  void demoOff() { v[DEMO] = 1; store.putUChar(CHOICE[DEMO].key, 1); }
  bool demo() const { return v[DEMO] == 0; }
  // Usual port speed of the chosen device, to try first. FLARM and SoftRF can both be set to others.
  uint32_t firstSpeed() const { return v[SOURCE] == 2 ? 38400 : 19200; }
  float speedPerKt() const { static const float F[] = {1, 1.852f, 1.15078f}; return F[v[SPEED]]; }
  float altPerM() const { return v[ALTITUDE] ? 1 : 3.28084f; }
  float rangeM() const { static const float F[] = {2000, 5000, 10000}; return F[v[RANGE]]; }
  uint8_t brightness() const { static const uint8_t F[] = {70, 130, 190, 255}; return F[min(v[BRIGHTNESS], 3)]; }
  bool sun() const { return v[BRIGHTNESS] == 4 || v[BRIGHTNESS] == 6; }  // sunlight enhancement
  bool boost() const { return v[BRIGHTNESS] >= 5; }                      // high brightness mode
  void endBoost() { if (boost()) v[BRIGHTNESS] = sun() ? 4 : 3; }        // Both leaves Sun, Boost leaves Max

 private:
  Preferences store;
};

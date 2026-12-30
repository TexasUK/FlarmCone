// Swipes and taps on the CST9217 touch controller. Register use follows the vario project's touch library.
#pragma once
#include <Arduino.h>
#include <Wire.h>

enum Gesture { NO_GESTURE, SWIPE_LEFT, SWIPE_RIGHT, TAP };

class Touch {
 public:
  int x = 0, y = 0;  // where the last tap was

  // Call after Wire has been started. If the chip does not answer yet, poll() keeps looking for it.
  bool begin() {
    pinMode(RST, OUTPUT);
    pinMode(INT, INPUT_PULLUP);
    attachInterrupt(INT, onInt, FALLING);
    reset();
    for (int i = 0; i < 6 && !present; i++) { delay(80); present = answers(); }
    return present;
  }
  void report() const {
    Serial.printf("# touch %s, INT %s, %lu signals, %lu positions, %lu failed reads, %lu stuck, %lu restarts\n", present ? "found" : "NOT FOUND",
                  digitalRead(INT) ? "high" : "low", (unsigned long)signals, (unsigned long)positions, (unsigned long)failed, (unsigned long)stuck, (unsigned long)resets);
  }
  // Each touch gives at most one gesture.
  Gesture poll() {
    uint32_t now = millis();
    if (!present) { search(now); return NO_GESTURE; }
    // The chip holds INT low until it is read. If that signal was missed, no other one would follow.
    if (pending || down || digitalRead(INT)) lowSince = now;
    else if (now - lowSince > 200) { stuck++; lowSince = now; pending = true; }
    if (now - last < 15 || (!pending && !down)) return NO_GESTURE;
    last = now;
    bool lifted = false;
    if (pending) {
      pending = false;
      int nx, ny;
      if (read(nx, ny)) {
        seen = now;
        positions++;
        if (!down) { down = true; used = false; x0 = nx; y0 = ny; t0 = now; }
        x = nx;
        y = ny;
      } else {
        lifted = true;
      }
    }
    if (errors >= 5) { present = down = false; tries = 0; reset(); return NO_GESTURE; }
    if (!down) return NO_GESTURE;
    if (lifted || now - seen > 1500) down = false;
    if (used) return NO_GESTURE;
    int dx = x - x0, dy = y - y0;
    if (abs(dx) >= 70 && abs(dx) >= abs(dy) * 3 / 2 && now - t0 < 1200) {
      used = true;
      return dx < 0 ? SWIPE_LEFT : SWIPE_RIGHT;
    }
    // A tap counts when the finger lifts, or after resting in one place.
    if (abs(dx) < 25 && abs(dy) < 25 && (!down || now - t0 > 350)) {
      used = true;
      return TAP;
    }
    return NO_GESTURE;
  }

 private:
  static const int ADDR = 0x5A, INT = 11, RST = 40;
  static volatile bool pending;
  static volatile uint32_t signals;
  static void onInt();
  bool present = false, down = false, used = false;
  uint32_t last = 0, seen = 0, t0 = 0;
  int x0 = 0, y0 = 0;
  uint32_t lowSince = 0, triedAt = 0;
  int errors = 0, tries = 0;                                // failed reads in a row, and searches since the last reset
  uint32_t positions = 0, failed = 0, stuck = 0, resets = 0;  // for report()

  void reset() {
    resets++;
    digitalWrite(RST, LOW);
    delay(10);
    digitalWrite(RST, HIGH);
    triedAt = millis();
    errors = 0;
    pending = false;
  }
  bool answers() {
    Wire.beginTransmission(ADDR);
    return Wire.endTransmission() == 0;
  }
  void search(uint32_t now) {
    if (now - triedAt < 250) return;
    triedAt = now;
    if (answers()) { present = true; tries = 0; Serial.println("# touch found again"); }
    else if (++tries >= 12) { tries = 0; reset(); }
  }
  bool fail() { failed++; errors++; return false; }

  bool read(int &px, int &py) {
    uint8_t b[10] = {};
    Wire.beginTransmission(ADDR);
    Wire.write(0xD0);
    Wire.write(0x00);
    if (Wire.endTransmission(false)) return fail();
    if (Wire.requestFrom(ADDR, 10) != 10) return fail();
    errors = 0;
    for (auto &v : b) v = Wire.read();
    Wire.beginTransmission(ADDR);  // acknowledge, so that the chip reports the next position
    Wire.write(0xD0);
    Wire.write(0x00);
    Wire.write(0xAB);
    Wire.endTransmission();
    if (b[6] != 0xAB || !(b[5] & 0x7F) || (b[0] & 0x0F) != 6) return false;
    px = 465 - (b[1] << 4 | b[3] >> 4);  // the sensor is mounted rotated by 180 degrees
    py = 465 - (b[2] << 4 | (b[3] & 0x0F));
    return true;
  }
};
volatile bool Touch::pending = false;
volatile uint32_t Touch::signals = 0;
void IRAM_ATTR Touch::onInt() { pending = true; signals++; }  // outside the class: the linker rejects it inline

// Swipes and taps on the CST9217 touch controller. Register use follows the vario project's touch library.
#pragma once
#include <Arduino.h>
#include <Wire.h>

enum Gesture { NO_GESTURE, SWIPE_LEFT, SWIPE_RIGHT, TAP };

class Touch {
 public:
  int x = 0, y = 0;  // where the last tap was

  // Call after Wire has been started.
  bool begin() {
    pinMode(RST, OUTPUT);
    digitalWrite(RST, LOW);
    delay(10);
    digitalWrite(RST, HIGH);
    delay(80);
    pinMode(INT, INPUT_PULLUP);
    Wire.beginTransmission(ADDR);
    present = Wire.endTransmission() == 0;
    if (present) attachInterrupt(INT, onInt, FALLING);
    return present;
  }
  // Each touch gives at most one gesture.
  Gesture poll() {
    uint32_t now = millis();
    if (!present || now - last < 15 || (!pending && !down)) return NO_GESTURE;
    last = now;
    bool lifted = false;
    if (pending) {
      pending = false;
      int nx, ny;
      if (read(nx, ny)) {
        seen = now;
        if (!down) { down = true; used = false; x0 = nx; y0 = ny; t0 = now; }
        x = nx;
        y = ny;
      } else {
        lifted = true;
      }
    }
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
  static void onInt();
  bool present = false, down = false, used = false;
  uint32_t last = 0, seen = 0, t0 = 0;
  int x0 = 0, y0 = 0;

  bool read(int &px, int &py) {
    uint8_t b[10] = {};
    Wire.beginTransmission(ADDR);
    Wire.write(0xD0);
    Wire.write(0x00);
    if (Wire.endTransmission(false)) return false;
    if (Wire.requestFrom(ADDR, 10) != 10) return false;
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
void IRAM_ATTR Touch::onInt() { pending = true; }  // outside the class: the linker rejects it inline

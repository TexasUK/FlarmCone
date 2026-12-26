// Swipe detection on the CST9217 touch controller. Register use follows the vario project's touch library.
#pragma once
#include <Arduino.h>
#include <Wire.h>

class Swipe {
 public:
  bool begin() {
    pinMode(RST, OUTPUT);
    digitalWrite(RST, LOW);
    delay(10);
    digitalWrite(RST, HIGH);
    delay(80);
    pinMode(INT, INPUT_PULLUP);
    Wire.begin(15, 14, 400000);
    Wire.setTimeOut(10);
    Wire.beginTransmission(ADDR);
    present = Wire.endTransmission() == 0;
    if (present) attachInterrupt(INT, onInt, FALLING);
    return present;
  }
  // Returns true once for each sideways swipe, as soon as the finger has moved far enough.
  bool poll() {
    uint32_t now = millis();
    if (!present || now - last < 15 || (!pending && !down)) return false;
    last = now;
    pending = false;
    int x, y;
    if (!read(x, y)) {
      if (down && now - seen > 120) down = false;
      return false;
    }
    seen = now;
    if (!down) { down = true; used = false; x0 = x; y0 = y; t0 = now; return false; }
    int dx = abs(x - x0), dy = abs(y - y0);
    if (used || dx < 70 || dx < dy * 3 / 2 || now - t0 > 1200) return false;
    return used = true;
  }

 private:
  static const int ADDR = 0x5A, INT = 11, RST = 40;
  static volatile bool pending;
  static void onInt();
  bool present = false, down = false, used = false;
  uint32_t last = 0, seen = 0, t0 = 0;
  int x0 = 0, y0 = 0;

  bool read(int &x, int &y) {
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
    x = b[1] << 4 | b[3] >> 4;
    y = b[2] << 4 | (b[3] & 0x0F);
    return true;
  }
};
volatile bool Swipe::pending = false;
void IRAM_ATTR Swipe::onInt() { pending = true; }  // outside the class: the linker rejects it inline

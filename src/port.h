// FLARM data port on the header's RXD pin (GPIO44, 3.3 V). Listens only: no transmit pin is set up,
// because commands can interrupt FLARM's warnings. Finds the port speed by itself.
#pragma once
#include <Arduino.h>
#include "driver/gpio.h"

class Port {
 public:
  static const int RX_PIN = 44;

  void begin() {
    Serial1.setRxBufferSize(4096);
    Serial1.begin(SPEED[at], SERIAL_8N1, RX_PIN, -1);
    gpio_pullup_en((gpio_num_t)RX_PIN);    // an unconnected pin stays quiet
  }
  // Where to start looking when the sender is known. All other speeds are still tried after it.
  void prefer(uint32_t baud) {
    if (locked) return;                    // already reading: nothing to look for
    for (size_t i = 0; i < sizeof(SPEED) / sizeof(*SPEED); i++) if (SPEED[i] == baud) at = i;
    Serial1.updateBaudRate(SPEED[at]);
    burst = 0;
  }
  // Calls take(char) for everything received. good = number of whole sentences understood so far.
  template <class F> void poll(const uint32_t &good, F take) {
    uint32_t now = millis();
    while (Serial1.available()) {
      if (!burst) burstAt = now;
      burst++;
      byteAt = now;
      take((char)Serial1.read());
    }
    if (good != seen) { seen = good; goodAt = now; locked = true; burst = 0; return; }
    if (locked && now - goodAt > 5000) { locked = false; burst = 0; }
    // FLARM sends a burst each second. If a whole burst made no sense, try the next speed.
    if (locked || burst < 8 || (now - byteAt < 80 && now - burstAt < 1500)) return;
    at = (at + 1) % (sizeof(SPEED) / sizeof(*SPEED));
    Serial1.updateBaudRate(SPEED[at]);
    burst = 0;
  }
  uint32_t speed() const { return locked ? SPEED[at] : 0; }                    // 0 = not found
  bool unreadable() const { return !locked && byteAt && millis() - byteAt < 3000; }  // a signal, but no sentences

 private:
  static constexpr uint32_t SPEED[] = {19200, 38400, 57600, 115200, 9600, 4800, 230400};
  size_t at = 0, burst = 0;
  uint32_t seen = 0, goodAt = 0, byteAt = 0, burstAt = 0;
  bool locked = false;
};
constexpr uint32_t Port::SPEED[];

// Alarm tones through the board's ES8311 audio chip and speaker connector.
// Pins and register values follow the vario project, which is known to work on this board.
#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "driver/i2s.h"

class Sound {
 public:
  volatile int level = 0;                   // FLARM alarm level to sound, 0 = quiet
  volatile uint32_t beeps[4] = {}, faults = 0;  // counters for testing

  // Call after Wire has been started.
  bool begin(int volume) {
    i2s_config_t c = {};
    c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
    c.sample_rate = RATE;
    c.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    c.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    c.dma_buf_count = 4;
    c.dma_buf_len = BLOCK;
    c.tx_desc_auto_clear = true;
    c.fixed_mclk = RATE * 256;
    if (i2s_driver_install(I2S_NUM_0, &c, 0, nullptr) != ESP_OK) return false;
    i2s_pin_config_t p = {};
    p.mck_io_num = 42;
    p.bck_io_num = 9;
    p.ws_io_num = 45;
    p.data_out_num = 8;
    p.data_in_num = I2S_PIN_NO_CHANGE;
    if (i2s_set_pin(I2S_NUM_0, &p) != ESP_OK) return false;

    if (!reg(0x00, 0x1F)) return false;     // reset
    delay(20);
    static const uint8_t INIT[][2] = {
        {0x00, 0x00}, {0x00, 0x80}, {0x01, 0x3F},                              // power on, clocks from MCLK
        {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10}, {0x05, 0x00}, {0x06, 0x03},  // dividers for 16 kHz
        {0x07, 0x00}, {0x08, 0xFF}, {0x09, 0x0C}, {0x0A, 0x0C},                // 16-bit I2S
        {0x0D, 0x01}, {0x0E, 0x02}, {0x12, 0x00}, {0x13, 0x10}, {0x1C, 0x6A}, {0x37, 0x08}};  // analogue and DAC on
    for (auto &r : INIT) if (!reg(r[0], r[1])) return false;
    pinMode(AMP, OUTPUT);
    digitalWrite(AMP, LOW);
    setVolume(volume);
    ok = true;
    xTaskCreatePinnedToCore(run, "sound", 4096, this, 3, nullptr, 0);
    return true;
  }
  void setVolume(int v) {                   // 0 off, 1..3
    static const uint8_t GAIN[4] = {0, 163, 179, 200};  // half-decibel steps, 191 = full scale
    muted = v == 0;
    reg(0x32, GAIN[constrain(v, 0, 3)]);
  }
  void fault() { once = FAULT; }            // falling tone, played once
  void sample() { once = SAMPLE; }          // two beeps, to hear the chosen volume

 private:
  static const int RATE = 16000, BLOCK = 128, AMP = 46;
  enum { NOTHING, FAULT, SAMPLE };
  volatile int once = NOTHING;
  volatile bool muted = false;
  bool ok = false;

  static bool reg(uint8_t r, uint8_t v) {
    Wire.beginTransmission(0x18);
    Wire.write(r);
    Wire.write(v);
    return Wire.endTransmission() == 0;
  }
  // Which tone sounds t ms into a pattern: more urgent is higher and faster.
  static int tone(int lvl, uint32_t t) {
    switch (lvl) {
      case 1: t %= 1500; return t < 100 || (t >= 200 && t < 300) ? 1200 : 0;
      case 2: t %= 1000; return t < 480 && t % 160 < 80 ? 1700 : 0;
      case 3: return t % 120 < 70 ? 2300 : 0;
    }
    return 0;
  }
  static void run(void *arg) {
    Sound &s = *(Sound *)arg;
    static int16_t out[BLOCK * 2];
    float phase = 0, amp = 0;
    int lvl = 0, playing = NOTHING, freq = 1200, lastTone = 0;
    uint32_t n = 0, quiet = 0;              // samples into the pattern, samples of silence
    for (;;) {
      int want = s.level;
      if (want != lvl) { lvl = want; n = 0; playing = NOTHING; }
      if (s.once != NOTHING) {
        if (!lvl) { playing = s.once; n = 0; if (playing == FAULT) s.faults++; }
        s.once = NOTHING;                   // an alarm always comes before the one-off tones
      }
      for (int i = 0; i < BLOCK; i++, n++) {
        uint32_t ms = n / (RATE / 1000);
        int f = 0;
        if (lvl) f = tone(lvl, ms);
        else if (playing == FAULT) f = ms < 200 ? 900 : ms < 260 ? 0 : ms < 520 ? 600 : 0;
        else if (playing == SAMPLE) f = ms < 300 ? tone(1, ms) : 0;
        if (playing != NOTHING && ms > 600) playing = NOTHING;
        if (f && f != lastTone && lvl) s.beeps[lvl]++;
        lastTone = f;
        if (s.muted) f = 0;
        if (f) freq = f;
        amp += constrain((f ? 0.6f : 0.0f) - amp, -0.01f, 0.01f);  // about 4 ms fades avoid clicks
        phase += TWO_PI * freq / RATE;
        if (phase > TWO_PI) phase -= TWO_PI;
        int16_t v = amp > 0 ? (int16_t)(amp * 32767 * (0.8f * sinf(phase) + 0.2f * sinf(3 * phase))) : 0;
        out[i * 2] = out[i * 2 + 1] = v;
        quiet = f ? 0 : quiet + 1;
      }
      digitalWrite(AMP, quiet < RATE * 3u ? HIGH : LOW);  // amplifier off when quiet, so it doesn't hiss
      size_t done;
      i2s_write(I2S_NUM_0, out, sizeof(out), &done, portMAX_DELAY);
    }
  }
};

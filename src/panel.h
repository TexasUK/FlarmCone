// Minimal CO5300 QSPI driver. Reset timing, start-up sequence and 40 MHz clock follow the
// vario project's driver, which is known to work on this board.
#pragma once
#include <Arduino.h>
#include "driver/spi_master.h"

namespace panel {
static const int CS = 12, SCK_ = 38, D0_ = 4, D1_ = 5, D2_ = 6, D3_ = 7, RST = 39;
static const int COL_OFFSET = 6;
static const size_t CHUNK = 16 * 1024;  // bytes per SPI transaction
static spi_device_handle_t dev;

static void cmd(uint8_t c, const uint8_t *data = nullptr, size_t n = 0) {
  spi_transaction_t t = {};
  t.flags = SPI_TRANS_MULTILINE_CMD | SPI_TRANS_MULTILINE_ADDR;
  t.cmd = 0x02;
  t.addr = (uint32_t)c << 8;
  if (n) {
    t.flags |= SPI_TRANS_USE_TXDATA;  // all commands here carry 4 bytes or fewer
    memcpy(t.tx_data, data, n);
    t.length = n * 8;
  }
  digitalWrite(CS, LOW);
  spi_device_polling_transmit(dev, &t);
  digitalWrite(CS, HIGH);
}
static void cmd1(uint8_t c, uint8_t v) { cmd(c, &v, 1); }

static void brightness(uint8_t v) { cmd1(0x51, v); }
// sun: raises contrast for bright surroundings. boost: high brightness mode, which has its own level.
static void sunlight(bool sun, bool boost) {
  cmd1(0x58, sun ? 0x06 : 0x00);   // enable, level high
  cmd1(0x63, boost ? 0xFF : 0x00);
  cmd1(0x66, boost ? 0x02 : 0x00);
}

static bool begin() {
  pinMode(CS, OUTPUT);
  digitalWrite(CS, HIGH);
  pinMode(RST, OUTPUT);
  digitalWrite(RST, LOW);
  delay(300);
  digitalWrite(RST, HIGH);
  delay(200);

  spi_bus_config_t bus = {};
  bus.data0_io_num = D0_;
  bus.data1_io_num = D1_;
  bus.sclk_io_num = SCK_;
  bus.data2_io_num = D2_;
  bus.data3_io_num = D3_;
  bus.max_transfer_sz = CHUNK + 8;
  bus.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_GPIO_PINS;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;

  spi_device_interface_config_t d = {};
  d.command_bits = 8;
  d.address_bits = 24;
  d.mode = 0;
  d.clock_speed_hz = 40000000;
  d.spics_io_num = -1;
  d.flags = SPI_DEVICE_HALFDUPLEX;
  d.queue_size = 1;
  if (spi_bus_add_device(SPI2_HOST, &d, &dev) != ESP_OK) return false;

  for (int i = 0; i < 3; i++) {  // repeated on purpose: the panel can miss the first attempt
    cmd1(0x11, 0x00); delay(120);  // sleep out
    cmd1(0xFE, 0x00);              // command page 0
    cmd1(0xC4, 0x80);              // QSPI mode
    cmd1(0x3A, 0x55);              // RGB565
    cmd1(0x53, 0x20);              // brightness control on
    cmd1(0x51, 0xFF);              // full brightness
    cmd(0x29); delay(20);          // display on
  }
  cmd1(0x36, 0x00);                // rotation 0, RGB order
  return true;
}

// px: big-endian RGB565 in internal DMA-capable RAM. x and y even, w and h even.
static void push(int x, int y, int w, int h, const uint8_t *px) {
  int x1 = x + COL_OFFSET, x2 = x1 + w - 1, y2 = y + h - 1;
  uint8_t c[4] = {(uint8_t)(x1 >> 8), (uint8_t)x1, (uint8_t)(x2 >> 8), (uint8_t)x2};
  uint8_t r[4] = {(uint8_t)(y >> 8), (uint8_t)y, (uint8_t)(y2 >> 8), (uint8_t)y2};
  cmd(0x2A, c, 4);
  cmd(0x2B, r, 4);
  cmd(0x2C);

  size_t left = (size_t)w * h * 2;
  bool first = true;
  digitalWrite(CS, LOW);
  while (left) {
    size_t n = min(left, CHUNK);
    spi_transaction_ext_t t = {};
    t.base.flags = SPI_TRANS_MODE_QIO;
    if (first) {
      t.base.cmd = 0x32;
      t.base.addr = 0x002C00;
      first = false;
    } else {
      t.base.flags |= SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
    }
    t.base.tx_buffer = px;
    t.base.length = n * 8;
    spi_device_transmit(dev, (spi_transaction_t *)&t);  // sleeps while DMA works, so the core stays free
    px += n;
    left -= n;
  }
  digitalWrite(CS, HIGH);
}
}  // namespace panel

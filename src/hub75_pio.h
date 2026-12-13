// Minimal PIO + DMA HUB75 driver for the Pimoroni Interstate 75 W (RP2350).
//
// Adapted from Pimoroni's hub75 driver (pimoroni-pico, MIT licence) and the
// Raspberry Pi pico-examples hub75 PIO programs (BSD-3-Clause), reduced to
// what this sketch needs: a plain 128x64 (1/32 scan) panel, RGB colour order.
//
// Pins (fixed by the board): RGB data GP0-5, row select GP6-10,
// clock GP11, latch GP12, OE GP13.
#pragma once

#include <Arduino.h>
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/clocks.h"
#include "hub75.pio.h"

class Hub75 {
public:
  static constexpr uint DATA_BASE_PIN = 0;
  static constexpr uint ROWSEL_BASE_PIN = 6;
  static constexpr uint ROWSEL_N_PINS = 5;
  static constexpr uint PIN_CLK = 11;
  static constexpr uint PIN_STB = 12; // latch is STB, OE is STB + 1
  static constexpr uint BIT_DEPTH = 10;
  // Pulse width scale; Pimoroni uses 6 for RP2350.
  static constexpr uint BRIGHTNESS = 6;

  Hub75(uint w, uint h) : width(w), height(h), buffer(new uint32_t[w * h]()) {}

  // Gamma-corrected 10-bit-per-channel pixel word.
  static uint32_t color(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)gamma10(b) << 20) | ((uint32_t)gamma10(g) << 10) | gamma10(r);
  }

  // Same, but without gamma correction (8-bit value scaled straight to 10 bit).
  // Gives brighter mid-tones, matching how the original sketch looked.
  static uint32_t colorLinear(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)b << 22 | (uint32_t)g << 12 | (uint32_t)r << 2);
  }

  // Linear pixel word from native 10-bit channel values (0..1023, clamped).
  static uint32_t color10(uint r, uint g, uint b) {
    if (r > 1023) r = 1023;
    if (g > 1023) g = 1023;
    if (b > 1023) b = 1023;
    return ((uint32_t)b << 20) | ((uint32_t)g << 10) | r;
  }

  void setPixel(uint x, uint y, uint32_t c) {
    if (x >= width || y >= height) return;
    // Rows N and N + height/2 are clocked out together, so they sit side by
    // side in the buffer.
    uint half = height / 2;
    uint idx = (y % half) * width * 2 + x * 2 + (y >= half ? 1 : 0);
    buffer[idx] = c;
  }

  void clear() {
    for (uint i = 0; i < width * height; ++i) buffer[i] = 0;
  }

  void begin() {
    self = this;
    pio_sm_claim(pio, SM_DATA);
    pio_sm_claim(pio, SM_ROW);

    dataOffset = pio_add_program(pio, &hub75_data_rgb888_program);
    rowOffset = pio_add_program(pio, &hub75_row_program);
    hub75_data_rgb888_program_init(pio, SM_DATA, dataOffset, DATA_BASE_PIN, PIN_CLK);
    hub75_row_program_init(pio, SM_ROW, rowOffset, ROWSEL_BASE_PIN, ROWSEL_N_PINS,
                           PIN_STB, clock_get_hz(clk_sys) / 4000000);

    dma = dma_claim_unused_channel(true);
    dma_channel_config cfg = dma_channel_get_default_config(dma);
    channel_config_set_transfer_data_size(&cfg, DMA_SIZE_32);
    channel_config_set_dreq(&cfg, pio_get_dreq(pio, SM_DATA, true));
    dma_channel_configure(dma, &cfg, &pio->txf[SM_DATA], nullptr, 0, false);

    // DMA_IRQ_1 to stay clear of whatever the Arduino core uses on IRQ_0.
    irq_add_shared_handler(DMA_IRQ_1, isr, PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    dma_channel_set_irq1_enabled(dma, true);
    irq_set_enabled(DMA_IRQ_1, true);

    row = 0;
    bit = 0;
    hub75_data_rgb888_set_shift(pio, SM_DATA, dataOffset, bit);
    dma_channel_set_trans_count(dma, width * 2, false);
    dma_channel_set_read_addr(dma, buffer, true);
  }

private:
  static constexpr uint SM_DATA = 0;
  static constexpr uint SM_ROW = 1;

  uint width, height;
  uint32_t *buffer;
  PIO pio = pio0;
  int dma = -1;
  uint dataOffset = 0, rowOffset = 0;
  uint row = 0, bit = 0;
  static inline Hub75 *self = nullptr;

  // 10-bit gamma (2.2) with a minimum step of 1 between adjacent values, so
  // dark shades stay distinct.
  static uint16_t gamma10(uint8_t v) {
    static uint16_t lut[256];
    static bool ready = false;
    if (!ready) {
      for (int i = 0; i < 256; ++i) {
        lut[i] = (uint16_t)(1024.0f * powf(i / 255.0f, 2.2f) + 0.5f);
        if (i > 0 && lut[i] <= lut[i - 1]) lut[i] = lut[i - 1] + 1;
        if (lut[i] > 1023) lut[i] = 1023;
      }
      ready = true;
    }
    return lut[v];
  }

  static void isr() {
    if (self && dma_channel_get_irq1_status(self->dma)) self->onDmaComplete();
  }

  void onDmaComplete() {
    dma_channel_acknowledge_irq1(dma);

    // Dummy pixels: the clock edge for pixel n lands in the middle of pixel
    // n + 1, so one more is needed to clock out the last real one.
    pio_sm_put_blocking(pio, SM_DATA, 0);
    pio_sm_put_blocking(pio, SM_DATA, 0);

    // Wait for the data SM to drain, and for the previous OE pulse to end.
    hub75_wait_tx_stall(pio, SM_DATA);
    hub75_wait_tx_stall(pio, SM_ROW);

    // Latch this row's data and pulse OE for a bitplane-weighted time.
    pio_sm_put_blocking(pio, SM_ROW, row | (BRIGHTNESS << 5 << bit));

    if (++row == height / 2) {
      row = 0;
      if (++bit == BIT_DEPTH) bit = 0;
      hub75_data_rgb888_set_shift(pio, SM_DATA, dataOffset, bit);
    }

    dma_channel_set_trans_count(dma, width * 2, false);
    dma_channel_set_read_addr(dma, &buffer[row * width * 2], true);
  }
};

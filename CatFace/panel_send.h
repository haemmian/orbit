// panel_send.h - sends whole frames to the AMOLED panel with DMA.
//
// The GFX library sends pixels 1024 at a time, swaps their bytes on the CPU and
// waits for each piece (about 210 small transfers a frame). Here one frame is
// one stream: the address window is set once, then each strip (already in the
// panel's byte order) goes out as a single queued DMA transfer while the CPU
// does other work. The next strip is queued while the last one is still on the
// wire, so the bus never pauses between strips.
//
// It shares the QSPI bus with the GFX library (which still sends all the
// commands), so the GFX bus must be created with is_shared_interface = true.
#pragma once
#include <Arduino.h>
#include "driver/spi_master.h"

namespace panel {

constexpr spi_host_device_t HOST = SPI2_HOST;   // the GFX library's ESP32QSPI_SPI_HOST
constexpr int MAX_BYTES = 16384;                // the GFX library sets the bus to 16392 bytes per transfer
constexpr int SLOTS = 4;                        // transfers queued at once

spi_device_handle_t dev = nullptr;
int csPin = -1;
int actualKhz = 0;
spi_transaction_ext_t tr[SLOTS];
int queued = 0;          // transfers in flight
bool firstOfFrame = true;

// Once, after gfx->begin(). False if the bus can't take a second device
// (then Orbit keeps sending through the GFX library).
bool begin(int cs, int hz) {
  csPin = cs;
  spi_device_interface_config_t c = {};
  c.command_bits = 8;
  c.address_bits = 24;
  c.mode = 0;
  c.clock_source = SPI_CLK_SRC_DEFAULT;
  c.clock_speed_hz = hz;
  c.spics_io_num = -1;   // chip select by hand: it stays low for the whole frame
  c.flags = SPI_DEVICE_HALFDUPLEX;
  c.queue_size = SLOTS;
  if (spi_bus_add_device(HOST, &c, &dev) != ESP_OK) { dev = nullptr; return false; }
  spi_device_get_actual_freq(dev, &actualKhz);
  Serial.printf("panel: DMA send ready, bus clock %d kHz\n", actualKhz);
  return true;
}

// Start a frame. The caller has just set the panel's address window (and
// RAMWR) through the GFX library.
void frameStart() {
  spi_device_acquire_bus(dev, portMAX_DELAY);
  digitalWrite(csPin, LOW);
  firstOfFrame = true;
  queued = 0;
}

// Wait for the oldest transfer still in flight. Returns its tag (user value).
int waitOne() {
  spi_transaction_t* done = nullptr;
  spi_device_get_trans_result(dev, &done, portMAX_DELAY);
  queued--;
  return done ? (int)(intptr_t)done->user : -1;
}

// Queue bytes (panel byte order, DMA-capable RAM, 4-byte aligned, <= MAX_BYTES).
// `tag` comes back from waitOne() when this transfer is done.
void queue(const void* data, int bytes, int tag) {
  spi_transaction_ext_t& t = tr[tag % SLOTS];
  memset(&t, 0, sizeof t);
  if (firstOfFrame) {
    t.base.flags = SPI_TRANS_MODE_QIO;
    t.base.cmd = 0x32;          // quad pixel write...
    t.base.addr = 0x003C00;     // ...RAMWRC: continue where the window points
    firstOfFrame = false;
  } else {   // the rest of the frame is plain pixel data
    t.base.flags = SPI_TRANS_MODE_QIO | SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR |
                   SPI_TRANS_VARIABLE_DUMMY;
  }
  t.base.tx_buffer = data;
  t.base.length = bytes * 8;
  t.base.user = (void*)(intptr_t)tag;
  spi_device_queue_trans(dev, &t.base, portMAX_DELAY);
  queued++;
}

// End the frame: wait for everything, raise chip select, give the bus back.
void frameEnd() {
  while (queued > 0) waitOne();
  digitalWrite(csPin, HIGH);
  spi_device_release_bus(dev);
}

// RGB565 in place: native little endian -> the panel's big endian.
inline void toPanelOrder(uint16_t* p, int n) {
  uint32_t* w = (uint32_t*)p;
  for (int i = 0; i < n / 2; i++) {
    const uint32_t v = w[i];
    w[i] = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
  }
  if (n & 1) p[n - 1] = (uint16_t)(p[n - 1] << 8 | p[n - 1] >> 8);
}

}  // namespace panel

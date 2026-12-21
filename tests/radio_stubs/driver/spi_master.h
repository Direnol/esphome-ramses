#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cassert>
using spi_host_device_t = int;
using spi_device_handle_t = void *;
using esp_err_t = int;
constexpr int SPI2_HOST=2, SPI_DMA_CH_AUTO=3, SPI_DEVICE_NO_DUMMY=1;
constexpr int ESP_OK=0, ESP_ERR_INVALID_STATE=1;
struct spi_bus_config_t { int mosi_io_num, miso_io_num, sclk_io_num, quadwp_io_num, quadhd_io_num, max_transfer_sz; };
struct spi_device_interface_config_t { int mode, clock_speed_hz, spics_io_num, flags, queue_size; };
struct spi_transaction_t { size_t length{}; const void *tx_buffer{}; void *rx_buffer{}; };
inline uint8_t radio_regs[64]{};
inline size_t wire_length{};
inline int spi_bus_initialize(int, const spi_bus_config_t *, int) { return 0; }
inline int spi_bus_add_device(int, const spi_device_interface_config_t *, void **out) { *out = radio_regs; return 0; }
inline int spi_device_transmit(void *, spi_transaction_t *t) {
  assert(reinterpret_cast<uintptr_t>(t->tx_buffer) % 4 == 0);
  assert(reinterpret_cast<uintptr_t>(t->rx_buffer) % 4 == 0);
  wire_length = t->length / 8;
  auto tx = static_cast<const uint8_t *>(t->tx_buffer);
  auto rx = static_cast<uint8_t *>(t->rx_buffer);
  // Model DMA writing full words, including padding.
  memset(rx, 0, (wire_length + 3) & ~size_t(3));
  rx[0] = 0xA5;
  auto addr = tx[0] & 0x3F;
  for (size_t i = 1; i < wire_length; ++i) {
    if (tx[0] & 0x80) rx[i] = radio_regs[(addr + i - 1) & 63];
    else radio_regs[(addr + i - 1) & 63] = tx[i];
  }
  return 0;
}

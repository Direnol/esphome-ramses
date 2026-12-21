#include "components/ramses_esp/cc1101_driver.h"
#include "components/ramses_esp/radio_frequency.h"
#include <cassert>
using namespace esphome::ramses_esp;
class TestRadio : public CC1101Driver {
public:
  TestRadio() { spi_handle_ = radio_regs; }
};
int main() {
  TestRadio radio;
  assert(radio.write_reg(0x0D, 0x21) == 0xA5);
  assert(wire_length == 2 && radio_regs[0x0D] == 0x21);
  assert(radio.read_reg(0x0D) == 0x21);
  uint8_t bytes[] = {1, 2, 3, 4, 5, 6, 7, 8};
  radio.write_fifo_burst(bytes, sizeof(bytes));
  assert(wire_length == 9);
  for (size_t n = 1; n <= 8; ++n) {
    radio.write_fifo_burst(bytes, n);
    assert(wire_length == n + 1);
  }
  radio.write_fifo_burst(bytes, 0);
  assert(wire_length == 9);
  assert(ramses_frequency_word(0) == 0x21656A);
  assert(ramses_frequency_word(62000) == 0x216606);
  assert(ramses_frequency_word(-62000) == 0x2164CE);
}

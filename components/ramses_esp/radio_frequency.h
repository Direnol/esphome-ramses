#pragma once
#include <cmath>
#include <cstdint>

namespace esphome::ramses_esp {
// Always derive from the stock register word; never accumulate corrections.
inline uint32_t ramses_frequency_word(int32_t offset_hz) {
  return static_cast<uint32_t>(0x21656A +
      static_cast<int64_t>(std::llround(offset_hz * 65536.0 / 26000000.0)));
}
} // namespace esphome::ramses_esp

#pragma once
#include "orcon_telemetry.h"
#include <array>
#include <string>
#include <vector>

namespace esphome::ramses_devices {
enum class Co2Number : uint8_t {
  LAST_RX,
  LAST_VALID,
  VALID_AGE,
  RX_INTERVAL,
  VALID_INTERVAL,
  MAX_VALID_INTERVAL,
  VALID_COUNT,
  INVALID_COUNT,
  REJECTED_COUNT,
  DUPLICATE_COUNT,
  STALE_COUNT,
  INVALID_UNKNOWN_COUNT,
  LAST_GAP,
  COUNT
};
enum class Co2Text : uint8_t { RAW, LAST_RESULT, STATUS, LAST_UNKNOWN, COUNT };
class Co2Diagnostics {
public:
  Co2Diagnostics() {
    numbers.fill(NAN);
    numbers[6] = numbers[7] = numbers[8] = numbers[9] = numbers[10] =
        numbers[11] = 0;
    texts[2] = "never_seen";
  }
  std::array<float, size_t(Co2Number::COUNT)> numbers;
  std::array<std::string, size_t(Co2Text::COUNT)> texts;
  uint64_t clock(uint32_t now) {
    if (!clock_started_) {
      clock_ms_ = now;
      clock_started_ = true;
    } else
      clock_ms_ += uint32_t(now - previous_clock_);
    previous_clock_ = now;
    return clock_ms_;
  }
  void age(uint64_t now) {
    numbers[2] = have_valid_ ? float(now - last_valid_ms_) / 1000 : NAN;
  }
  void observe(const ramses_esp::RamsesMessage &msg, OrconRouteResult route,
               const OrconValues &values, uint64_t now) {
    texts[0] =
        hex(msg.payload, std::min<size_t>(msg.n_payload, RAMSES_MAX_PAYLOAD));
    numbers[0] = double(now) / 1000;
    std::vector<uint8_t> key{
        uint8_t(msg.type), uint8_t(msg.fields & ~RAMSES_F_RSSI),
        msg.opcode[0],     msg.opcode[1],
        msg.len,           msg.n_payload};
    if (msg.fields & RAMSES_F_PARAM0)
      key.push_back(msg.param[0]);
    if (msg.fields & RAMSES_F_PARAM1)
      key.push_back(msg.param[1]);
    for (size_t i = 0; i < 3; ++i)
      if (msg.fields & (RAMSES_F_ADDR0 << i))
        key.insert(key.end(), msg.addr[i], msg.addr[i] + 3);
    key.insert(key.end(), msg.payload,
               msg.payload +
                   std::min<size_t>(msg.n_payload, RAMSES_MAX_PAYLOAD));
    duplicate_ = false;
    for (auto &entry : cache_)
      if (entry.used && entry.key == key && now - entry.at < 500) {
        duplicate_ = true;
        break;
      }
    if (duplicate_)
      ++numbers[9];
    else {
      cache_[cache_index_++ % cache_.size()] = {key, now, true};
      if (have_rx_)
        numbers[3] = double(now - last_logical_rx_) / 1000;
      last_logical_rx_ = now;
      have_rx_ = true;
    }
    const char *result = nullptr;
    switch (route) {
    case OrconRouteResult::WRONG_SOURCE:
      result = "wrong_source";
      break;
    case OrconRouteResult::REJECTED_RP:
      result = "rejected_rp";
      break;
    case OrconRouteResult::WRONG_DESTINATION:
      result = "wrong_destination";
      break;
    case OrconRouteResult::REJECTED_VERB:
      result = "rejected_verb";
      break;
    case OrconRouteResult::UNSUPPORTED_ADDRESSING:
      result = "unsupported_addressing";
      break;
    case OrconRouteResult::ACCEPTED:
      break;
    }
    if (result) {
      if (!duplicate_)
        ++numbers[8];
    } else {
      if (msg.n_payload != msg.len || msg.n_payload != 3)
        result = "unsupported_length";
      else if (msg.payload[0] != 0)
        result = "unsupported_index";
      else
        result = values.present[0] && !std::isnan(values.values[0])
                     ? "valid"
                     : "invalid_value";
      if (!duplicate_) {
        if (std::string(result) == "valid") {
          ++numbers[6];
          if (have_logical_valid_) {
            numbers[4] = double(now - last_logical_valid_) / 1000;
            numbers[5] = std::isnan(numbers[5])
                             ? numbers[4]
                             : std::max(numbers[5], numbers[4]);
          }
          last_logical_valid_ = now;
          have_logical_valid_ = true;
        } else
          ++numbers[7];
      }
    }
    texts[1] = result;
    age(now);
  }
  // Called at the real CO2 publication, including RF duplicates. Returns a
  // transition for INFO logging.
  const char *publication(float value, uint64_t now, bool stale) {
    if (!std::isnan(value)) {
      bool recovery = gap_open_;
      if (gap_open_) {
        numbers[12] = double(now - gap_start_) / 1000;
        gap_open_ = false;
      }
      have_valid_ = true;
      last_valid_ms_ = now;
      numbers[1] = double(now) / 1000;
      numbers[2] = 0;
      valid_ = true;
      texts[2] = "valid";
      return recovery ? "recovered" : nullptr;
    }
    if (valid_) {
      valid_ = false;
      gap_open_ = true;
      gap_start_ = now;
      ++numbers[stale ? 10 : 11];
      ++transition_;
      age(now);
      texts[3] = "#" + std::to_string(transition_) + " " +
                 (stale ? "stale" : "invalid_value") +
                 " uptime_s=" + std::to_string(now / 1000) +
                 " valid_age_s=" + std::to_string(uint64_t(numbers[2]));
      if (!stale)
        texts[3] += " payload=" + texts[0];
      texts[2] = stale ? "stale" : "invalid_value";
      return stale ? "stale" : "invalid_value";
    }
    texts[2] = stale ? "stale" : "invalid_value";
    return nullptr;
  }
  static std::string hex(const uint8_t *p, size_t n) {
    const char *digits = "0123456789ABCDEF";
    std::string out;
    for (size_t i = 0; i < n; ++i) {
      out += digits[p[i] >> 4];
      out += digits[p[i] & 15];
    }
    return out;
  }

private:
  struct Entry {
    std::vector<uint8_t> key;
    uint64_t at{0};
    bool used{false};
  };
  std::array<Entry, 32> cache_{};
  size_t cache_index_{0};
  bool clock_started_{false}, have_rx_{false}, have_valid_{false},
      have_logical_valid_{false}, valid_{false}, gap_open_{false},
      duplicate_{false};
  uint32_t previous_clock_{0}, transition_{0};
  uint64_t clock_ms_{0}, last_logical_rx_{0}, last_valid_ms_{0},
      last_logical_valid_{0}, gap_start_{0};
};
} // namespace esphome::ramses_devices

#pragma once
#include "components/ramses_esp/ramses_hrc.h"
#include "orcon_profile.h"
#include "orcon_telemetry.h"
#include <array>
#include <functional>
#include <map>

namespace esphome::ramses_devices {
using ramses_esp::RamsesAddress;
using ramses_esp::RamsesMessage;
struct OrconModeState {
  int mode{-1};
  int minutes{-1};
  bool timer{false};
  bool full{false};
};
inline OrconModeState orcon_mode_state(const RamsesMessage &msg) {
  OrconModeState state;
  if (!ramses_esp::is_hrc_status(msg))
    return state;
  if (msg.opcode[1] == 0xD9 && msg.len == 17) {
    if (msg.payload[2] >= 1 && msg.payload[2] <= 5)
      state.mode = msg.payload[2] - 1;
  } else if (msg.opcode[1] == 0xDA) {
    state.full = true;
    int code = msg.payload[18];
    if (code >= 1 && code <= 3)
      state.mode = code;
    else if (code == 0x18 || code == 0x58)
      state.mode = 4;
    else if (code >= 0x0B && code <= 0x0D) {
      state.mode = code - 0x0A;
      state.timer = true;
    } else if (code == 0x15) {
      state.mode = 0;
      state.timer = true;
    }
    int minutes = (int(msg.payload[21]) << 8) | msg.payload[22];
    if (minutes <= 1440)
      state.minutes = minutes;
  }
  return state;
}
inline RamsesMessage orcon_control_message(const RamsesAddress &remote,
                                           const RamsesAddress &unit, int mode,
                                           bool timer, bool self) {
  using namespace ramses_esp;
  if (!timer) {
    const FanPresetMode modes[] = {FanPresetMode::LOW, FanPresetMode::MEDIUM,
                                   FanPresetMode::HIGH, FanPresetMode::AUTO};
    return orcon_command(remote, unit, modes[mode - 1], self);
  }
  auto builder = RamsesMessageBuilder::info().from(remote);
  if (self)
    builder.addr2(remote);
  else
    builder.to(unit);
  const uint8_t payloads[][7] = {{0, 0x52, 0x0C, 0, 4, 4, 4},
                                 {0, 0x12, 0x3C, 1, 4, 4, 4},
                                 {0, 0x52, 0x0D, 2, 4, 4, 4},
                                 {0, 0x12, 0x3C, 3, 4, 4, 4}};
  return builder.opcode(0x22F3).payload(payloads[mode], 7);
}
inline std::string orcon_number(float value) {
  char buffer[32];
  snprintf(buffer, sizeof(buffer), "%.3f", value);
  std::string text(buffer);
  while (text.back() == '0')
    text.pop_back();
  if (text.back() == '.')
    text.pop_back();
  return text;
}
inline std::string orcon_mode_name(int mode) {
  return mode == 4 ? "Авто" : std::to_string(mode);
}
inline std::string orcon_hex(const uint8_t *bytes, size_t count) {
  static const char digits[] = "0123456789ABCDEF";
  std::string result;
  for (size_t i = 0; i < count; ++i) {
    result += digits[bytes[i] >> 4];
    result += digits[bytes[i] & 15];
  }
  return result;
}
inline bool orcon_probe_reply(const RamsesMessage &msg,
                              const RamsesAddress &target,
                              const RamsesAddress &source,
                              const std::string &code, uint32_t sent_at,
                              uint32_t now) {
  return uint32_t(now - sent_at) < 6000 &&
         msg.type == ramses_esp::RAMSES_MSG_RP && msg.len == msg.n_payload &&
         msg.len <= RAMSES_MAX_PAYLOAD &&
         (msg.received_at_ms == 0 ||
          int32_t(msg.received_at_ms - sent_at) > 0) &&
         RamsesAddress::from_bytes(msg.addr[0]) == target &&
         RamsesAddress::from_bytes(msg.addr[1]) == source &&
         (msg.fields & (RAMSES_F_ADDR0 | RAMSES_F_ADDR1 | RAMSES_F_ADDR2)) ==
             (RAMSES_F_ADDR0 | RAMSES_F_ADDR1) &&
         orcon_hex(msg.opcode, 2) == code;
}
class OrconState {
public:
  RamsesAddress unit, remote;
  std::vector<RamsesAddress> known, local_sources;
  bool self_commands{false};
  std::string rx_scope{"off"}, last_command, last_passive_command,
      last_passive_rx;
  OrconModeState actual;
  uint32_t command_counter{0}, rx_counter{0};
  std::function<bool(const RamsesMessage &)> send;
  bool command(int mode, bool timer, uint32_t now) {
    if ((!timer && (mode < 1 || mode > 4)) || (timer && (mode < 0 || mode > 3)))
      return false;
    ++command_counter;
    pending_ = false;
    desired_ = {mode,
                timer ? (mode == 0   ? 720
                         : mode == 2 ? 780
                                     : 60)
                      : -1,
                timer, true};
    bool ok = send && send(orcon_control_message(remote, unit, mode, timer,
                                                 self_commands));
    sent_at_ = now;
    pending_ = ok;
    command_result_(ok ? "queued" : "error");
    return ok;
  }
  void scope(const std::string &value, uint32_t now) {
    rx_scope = value;
    window_start_ = now;
    if (value == "all") {
      dedup_ = {};
      rate_count_ = 0;
    }
  }
  void tick(uint32_t now) {
    if (rx_scope == "all" && uint32_t(now - window_start_) >= 600000)
      rx_scope = "off";
    if (pending_ && uint32_t(now - sent_at_) >= 20000) {
      pending_ = false;
      command_result_("timeout");
    }
  }
  bool is_known(const RamsesAddress &address) const {
    return address == unit ||
           std::find(known.begin(), known.end(), address) != known.end();
  }
  std::map<std::string, std::string> receive(const RamsesMessage &msg,
                                             uint32_t now) {
    using namespace ramses_esp;
    tick(now);
    if (static_cast<unsigned>(msg.type) >= RAMSES_MSG_MAX ||
        msg.len != msg.n_payload || msg.len > RAMSES_MAX_PAYLOAD ||
        !(msg.fields & (RAMSES_F_ADDR0 | RAMSES_F_ADDR2)))
      return {};
    auto source = RamsesAddress::from_bytes(
        msg.addr[(msg.fields & RAMSES_F_ADDR0) ? 0 : 2]);
    if (source == remote ||
        std::find(local_sources.begin(), local_sources.end(), source) !=
            local_sources.end())
      return {}; // Neither local commands nor their RF echoes are passive
                 // evidence.
    auto flags =
        msg.fields & (RAMSES_F_ADDR0 | RAMSES_F_ADDR1 | RAMSES_F_ADDR2);
    bool self = flags == RAMSES_F_ADDR2 ||
                (flags == (RAMSES_F_ADDR0 | RAMSES_F_ADDR2) &&
                 RamsesAddress::from_bytes(msg.addr[2]) == source);
    bool direct = (flags & (RAMSES_F_ADDR0 | RAMSES_F_ADDR1)) ==
                  (RAMSES_F_ADDR0 | RAMSES_F_ADDR1);
    auto destination =
        direct ? RamsesAddress::from_bytes(msg.addr[1]) : RamsesAddress{};
    bool broadcast = direct && destination.dev_class == 63;
    bool related =
        (self && is_known(source)) || (direct && destination == unit);
    bool status = hrc_status_matches(msg, unit, remote);
    if (status) {
      auto state = orcon_mode_state(msg);
      // A short status cannot establish timer duration or cancel a known timer.
      if (state.mode >= 0 && (state.full || !actual.timer))
        actual = state;
      if (pending_ &&
          (msg.received_at_ms == 0 ||
           int32_t(msg.received_at_ms - sent_at_) > 0) &&
          state.mode == desired_.mode &&
          ((desired_.timer && state.full && state.timer &&
            state.minutes <= desired_.minutes &&
            state.minutes >= desired_.minutes - 1) ||
           (!desired_.timer && !state.timer &&
            (state.full || !actual.timer)))) {
        pending_ = false;
        command_result_("confirmed");
      }
    }
    auto values = decode_orcon(msg);
    uint16_t code = (uint16_t(msg.opcode[0]) << 8) | msg.opcode[1];
    if (msg.type == RAMSES_MSG_I && related) {
      auto button = values.values[size_t(OrconField::LAST_BUTTON_CODE)];
      if (!std::isnan(button)) {
        int button_code = int(button);
        int mode = button_code <= 4   ? button_code
                   : button_code == 8 ? 0
                                      : button_code - 4;
        int minutes = button_code <= 4 ? -1
                      : mode == 0      ? 720
                      : mode == 2      ? 780
                                       : 60;
        last_passive_command =
            source.to_string() + " · " + orcon_mode_name(mode);
        if (minutes >= 0)
          last_passive_command += " · " + std::to_string(minutes) + " min";
        last_passive_command += self ? " · self" : " · direct";
        last_passive_command += " #" + std::to_string(++passive_counter_);
      }
      if (status || code == 0x1298 || code == 0x12A0 || code == 0x31E0) {
        last_passive_rx = "#" + std::to_string(++rx_counter) + " " +
                          source.to_string() + " " + orcon_hex(msg.opcode, 2);
        if (status) {
          auto mode = orcon_mode_state(msg);
          if (mode.mode >= 0)
            last_passive_rx += " mode=" + orcon_mode_name(mode.mode);
        }
        const char *names[] = {"CO2 ppm",      "extract %",  "outdoor %",
                               "exhaust C",    "supply C",   "extract C",
                               "outdoor C",    "bypass %",   "exhaust %",
                               "supply %",     "timer min",  "supply m3/h",
                               "exhaust m3/h", "demand raw", "RX raw",
                               "button",       "humidity %"};
        for (size_t i = 0; i < ORCON_FIELD_COUNT; ++i)
          if (values.present[i] && !std::isnan(values.values[i]) &&
              last_passive_rx.size() < 175)
            last_passive_rx += " " + std::string(names[i]) + "=" +
                               orcon_number(values.values[i]);
        if (last_passive_rx.size() > 230)
          last_passive_rx.resize(230);
      }
    }
    bool include = rx_scope == "all" ||
                   (rx_scope == "known" && is_known(source)) ||
                   (rx_scope == "related" &&
                    (is_known(source) || (direct && destination == unit)));
    if (!include || rx_scope == "off")
      return {};
    auto key = msg.to_raw_frame();
    for (auto &entry : dedup_)
      if (entry.key == key && uint32_t(now - entry.at) < 500)
        return {};
    if (uint32_t(now - rate_start_) >= 1000) {
      rate_start_ = now;
      rate_count_ = 0;
    }
    if (rate_count_ >= 10)
      return {};
    ++rate_count_;
    dedup_[dedup_index_++ % dedup_.size()] = {key, now};
    const char *verbs[] = {"RQ", "I", "W", "RP"};
    std::map<std::string, std::string> data{
        {"source_id", source.to_string()},
        {"destination_id", destination.to_string()},
        {"scope", self        ? "self"
                  : broadcast ? "broadcast"
                              : "direct"},
        {"rx_scope", rx_scope},
        {"verb", verbs[msg.type]},
        {"code", orcon_hex(msg.opcode, 2)},
        {"payload", orcon_hex(msg.payload, msg.len)}};
    if (self)
      data["destination_id"] = "";
    if (msg.rx_fields & RAMSES_F_RSSI) {
      char raw[4];
      snprintf(raw, sizeof(raw), "%03u", msg.rssi);
      data["rx_raw"] = raw;
    }
    const char *keys[] = {"co2_ppm",
                          "extract_humidity_pct",
                          "outdoor_humidity_pct",
                          "exhaust_temperature_c",
                          "supply_temperature_c",
                          "extract_temperature_c",
                          "outdoor_temperature_c",
                          "bypass_pct",
                          "exhaust_fan_pct",
                          "supply_fan_pct",
                          "timer_minutes",
                          "supply_airflow_m3_h",
                          "exhaust_airflow_m3_h",
                          "demand_raw",
                          "rx_raw",
                          "button_code",
                          "humidity_pct"};
    for (size_t i = 0; i < ORCON_FIELD_COUNT; ++i)
      if (i != size_t(OrconField::RX_RAW) && values.present[i] &&
          !std::isnan(values.values[i]))
        data[keys[i]] = orcon_number(values.values[i]);
    if (status) {
      auto mode = orcon_mode_state(msg);
      if (mode.mode >= 0)
        data["mode"] = orcon_mode_name(mode.mode);
    }
    return data;
  }

private:
  void command_result_(const char *result) {
    last_command = "#" + std::to_string(command_counter) + " " +
                   orcon_mode_name(desired_.mode);
    if (desired_.timer)
      last_command += " " + std::to_string(desired_.minutes) + " min";
    last_command += " · " + std::string(result);
  }
  struct Entry {
    std::vector<uint8_t> key;
    uint32_t at{0};
  };
  std::array<Entry, 32> dedup_{};
  size_t dedup_index_{0};
  uint32_t sent_at_{0}, window_start_{0}, passive_counter_{0}, rate_start_{0};
  uint8_t rate_count_{0};
  bool pending_{false};
  OrconModeState desired_;
};
} // namespace esphome::ramses_devices

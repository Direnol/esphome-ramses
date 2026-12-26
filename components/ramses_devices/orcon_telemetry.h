#pragma once

#include "components/ramses_esp/ramses_decoder.h"
#include <array>
#include <cmath>

namespace esphome::ramses_devices {

enum class OrconField : uint8_t {
  CO2, EXTRACT_HUMIDITY, OUTDOOR_HUMIDITY, EXHAUST_TEMPERATURE,
  SUPPLY_TEMPERATURE, EXTRACT_TEMPERATURE, OUTDOOR_TEMPERATURE,
  BYPASS_POSITION, EXHAUST_FAN_SPEED, SUPPLY_FAN_SPEED, TIMER_REMAINING,
  SUPPLY_AIRFLOW, EXHAUST_AIRFLOW, DEMAND_RAW, RX_RAW, LAST_BUTTON_CODE,
  HUMIDITY, COUNT
};
constexpr size_t ORCON_FIELD_COUNT = static_cast<size_t>(OrconField::COUNT);
struct OrconValues {
  std::array<float, ORCON_FIELD_COUNT> values;
  std::array<bool, ORCON_FIELD_COUNT> present{};
  OrconValues() { values.fill(NAN); }
  void put(OrconField field, float value) {
    auto index = static_cast<size_t>(field);
    present[index] = true;
    values[index] = value;
  }
};

// This installation profile deliberately leaves the generic vendor decoder intact.
inline OrconValues decode_orcon(const ramses_esp::RamsesMessage &msg) {
  OrconValues out;
  auto p = msg.payload;
  size_t n = msg.n_payload;
  if (n != msg.len || n > RAMSES_MAX_PAYLOAD) return out;
  auto word = [p](size_t i) { return uint16_t((uint16_t(p[i]) << 8) | p[i + 1]); };
  auto co2 = [](uint16_t value) -> float { return value > 0 && value < 0x7FFF ? value : NAN; };
  uint16_t code = (uint16_t(msg.opcode[0]) << 8) | msg.opcode[1];
  if (code == 0x31DA && (n == 29 || n == 30) && p[0] == 0) {
    auto generic = ramses_esp::HvacTelemetryPayload::decode(p, n);
    if (!generic) return out;
    out.put(OrconField::CO2, co2(word(3)));
    out.put(OrconField::EXTRACT_HUMIDITY, p[5] <= 100 ? p[5] : NAN);
    out.put(OrconField::OUTDOOR_HUMIDITY, p[6] <= 100 ? p[6] : NAN);
    for (size_t i = 0; i < 4; ++i) {
      uint16_t raw = word(7 + i * 2);
      float value = static_cast<int16_t>(raw) / 100.0f;
      if (raw == 0x7FFF || raw == 0xFFFF || raw == 0x31FF || value < -60 || value > 90) value = NAN;
      out.put(static_cast<OrconField>(size_t(OrconField::EXHAUST_TEMPERATURE) + i), value);
    }
    out.put(OrconField::BYPASS_POSITION, p[17] <= 200 ? p[17] / 2.0f : NAN);
    out.put(OrconField::EXHAUST_FAN_SPEED, p[19] <= 200 ? p[19] / 2.0f : NAN);
    out.put(OrconField::SUPPLY_FAN_SPEED, p[20] <= 200 ? p[20] / 2.0f : NAN);
    out.put(OrconField::TIMER_REMAINING, word(21) <= 1440 ? word(21) : NAN);
    out.put(OrconField::SUPPLY_AIRFLOW, word(25) < 0x7FFF ? word(25) * 0.036f : NAN);
    out.put(OrconField::EXHAUST_AIRFLOW, word(27) < 0x7FFF ? word(27) * 0.036f : NAN);
  } else if (code == 0x1298 && n == 3 && p[0] == 0) {
    out.put(OrconField::CO2, co2(word(1)));
  } else if (code == 0x31E0 && n == 8 && p[4] == 1 && p[5] == 0 && p[7] == 0) {
    out.put(OrconField::DEMAND_RAW, p[6]);
  } else if (code == 0x12A0 && (n == 3 || n == 7) && p[0] == 0) {
    out.put(OrconField::HUMIDITY, p[1] <= 100 ? p[1] : NAN);
  } else if (code == 0x22F1 && n == 3 && p[0] == 0 && p[2] == 4 && p[1] >= 1 && p[1] <= 4) {
    out.put(OrconField::LAST_BUTTON_CODE, p[1]);
  } else if (code == 0x22F3 && n == 7) {
    const uint8_t timers[][7] = {{0,0x12,0x3C,1,4,4,4}, {0,0x52,0x0D,2,4,4,4},
                                {0,0x12,0x3C,3,4,4,4}, {0,0x52,0x0C,0,4,4,4}};
    for (size_t i = 0; i < 4; ++i)
      if (std::equal(p, p + 7, timers[i])) out.put(OrconField::LAST_BUTTON_CODE, 5 + i);
  }
  if (msg.rx_fields & RAMSES_F_RSSI) out.put(OrconField::RX_RAW, msg.rssi);
  return out;
}

enum class OrconRouteResult {
  ACCEPTED,
  WRONG_SOURCE,
  REJECTED_RP,
  WRONG_DESTINATION,
  REJECTED_VERB,
  UNSUPPORTED_ADDRESSING
};
inline OrconRouteResult
orcon_route_result(const ramses_esp::RamsesMessage &msg,
                   const ramses_esp::RamsesAddress &source,
                   const ramses_esp::RamsesAddress &unit,
                   const ramses_esp::RamsesAddress &local, bool accept_rp) {
  using namespace ramses_esp;
  if (!(msg.fields & RAMSES_F_ADDR0) ||
      RamsesAddress::from_bytes(msg.addr[0]) != source)
    return OrconRouteResult::WRONG_SOURCE;
  auto flags = msg.fields & (RAMSES_F_ADDR0 | RAMSES_F_ADDR1 | RAMSES_F_ADDR2);
  bool self = flags == (RAMSES_F_ADDR0 | RAMSES_F_ADDR2);
  bool direct = flags == (RAMSES_F_ADDR0 | RAMSES_F_ADDR1);
  if (msg.type == RAMSES_MSG_RP && !accept_rp)
    return OrconRouteResult::REJECTED_RP;
  if (msg.type != RAMSES_MSG_I && msg.type != RAMSES_MSG_RP)
    return OrconRouteResult::REJECTED_VERB;
  if (msg.type == RAMSES_MSG_I && self)
    return RamsesAddress::from_bytes(msg.addr[2]) == source
               ? OrconRouteResult::ACCEPTED
               : OrconRouteResult::WRONG_DESTINATION;
  if (!direct)
    return OrconRouteResult::UNSUPPORTED_ADDRESSING;
  bool correct =
      msg.type == RAMSES_MSG_I
          ? (!unit.is_valid || RamsesAddress::from_bytes(msg.addr[1]) == unit)
          : (local.is_valid && RamsesAddress::from_bytes(msg.addr[1]) == local);
  return correct ? OrconRouteResult::ACCEPTED
                 : OrconRouteResult::WRONG_DESTINATION;
}
inline bool orcon_route(const ramses_esp::RamsesMessage &msg,
                        const ramses_esp::RamsesAddress &source,
                        const ramses_esp::RamsesAddress &unit,
                        const ramses_esp::RamsesAddress &local,
                        bool accept_rp) {
  return orcon_route_result(msg, source, unit, local, accept_rp) ==
         OrconRouteResult::ACCEPTED;
}
} // namespace esphome::ramses_devices

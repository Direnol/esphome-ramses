#pragma once
#include "esphome/core/defines.h"
#ifdef USE_SENSOR
#include "orcon_telemetry.h"
#include "ramses_entity.h"
#include "esphome/components/sensor/sensor.h"

namespace esphome::ramses_devices {
class RamsesTelemetry : public Component, public RamsesEntityBase {
 public:
  void set_unit(const std::string &value) { unit_ = ramses_esp::RamsesAddress::from_string(value); }
  void set_local_address(const std::string &value) { local_ = ramses_esp::RamsesAddress::from_string(value); }
  void set_accept_rp(bool value) { accept_rp_ = value; }
  void set_stale_after(uint32_t value) { stale_after_ = value; }
  void set_field(uint8_t index, sensor::Sensor *sensor) { sensors_[index] = sensor; }
  void setup() override { setup_base(); }
  void loop() override {
    auto now = now_();
    for (size_t i = 0; i < ORCON_FIELD_COUNT; ++i)
      if (fresh_[i] && uint32_t(now - updated_[i]) >= stale_after_) {
        fresh_[i] = false;
        if (sensors_[i]) sensors_[i]->publish_state(NAN);
      }
  }
 protected:
  virtual uint32_t now_() const { return millis(); }
  bool matches(const ramses_esp::RamsesMessage &msg) const override {
    return orcon_route(msg, device_address_, unit_, local_, accept_rp_);
  }
  void handle_message(const ramses_esp::RamsesMessage &msg) override {
    auto values = decode_orcon(msg);
    for (size_t i = 0; i < ORCON_FIELD_COUNT; ++i)
      if (sensors_[i] && values.present[i]) {
        sensors_[i]->publish_state(values.values[i]);
        fresh_[i] = !std::isnan(values.values[i]);
        updated_[i] = now_();
      }
  }
  ramses_esp::RamsesAddress unit_, local_;
  bool accept_rp_{false};
  uint32_t stale_after_{600000};
  std::array<sensor::Sensor *, ORCON_FIELD_COUNT> sensors_{};
  std::array<uint32_t, ORCON_FIELD_COUNT> updated_{};
  std::array<bool, ORCON_FIELD_COUNT> fresh_{};
};
} // namespace esphome::ramses_devices
#endif

#pragma once
#include "esphome/core/defines.h"
#ifdef USE_SENSOR
#include "components/ramses_esp/ramses_hrc.h"
#include "components/ramses_esp/ramses_poller.h"
#include "esphome/components/sensor/sensor.h"
#include "orcon_telemetry.h"
#include "ramses_entity.h"
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif

namespace esphome::ramses_devices {
class RamsesTelemetry : public Component, public RamsesEntityBase {
 public:
  void set_unit(const std::string &value) { unit_ = ramses_esp::RamsesAddress::from_string(value); }
  void set_local_address(const std::string &value) { local_ = ramses_esp::RamsesAddress::from_string(value); }
  void set_accept_rp(bool value) { accept_rp_ = value; }
  void set_stale_after(uint32_t value) { stale_after_ = value; }
  void set_field(uint8_t index, sensor::Sensor *sensor) { sensors_[index] = sensor; }
  void set_poll(uint32_t interval_ms, uint32_t timeout_ms,
                uint32_t startup_delay_ms) {
    poll_interval_ms_ = interval_ms;
    poll_timeout_ms_ = timeout_ms;
    poll_startup_delay_ms_ = startup_delay_ms;
  }
  void set_link_timeout(uint32_t value) { link_timeout_ms_ = value; }
#ifdef USE_BINARY_SENSOR
  void set_radio_link(binary_sensor::BinarySensor *sensor) {
    radio_link_ = sensor;
  }
#endif
#ifdef USE_TEXT_SENSOR
  void set_poll_status(text_sensor::TextSensor *sensor) {
    poll_status_ = sensor;
  }
#endif
  void setup() override {
    setup_base();
#ifdef USE_BINARY_SENSOR
    if (radio_link_)
      radio_link_->publish_state(false);
#endif
#ifdef USE_ESP_IDF
    if (parent_ && poll_interval_ms_)
      parent_->register_hrc_poll(device_address_, local_, poll_interval_ms_,
                                 poll_timeout_ms_, poll_startup_delay_ms_);
#endif
  }
  void loop() override {
    auto now = now_();
#ifdef USE_BINARY_SENSOR
    if (link_alive_ && uint32_t(now - last_status_ms_) >= link_timeout_ms_) {
      link_alive_ = false;
      if (radio_link_)
        radio_link_->publish_state(false);
    }
#endif
#if defined(USE_ESP_IDF) && defined(USE_TEXT_SENSOR)
    if (parent_ && poll_status_) {
      auto task = parent_->poller().get_hrc_poll(device_address_);
      if (task &&
          (!poll_status_published_ || last_poll_result_ != task->result ||
           last_poll_paused_ != task->paused)) {
        poll_status_->publish_state(
            task->paused ? "paused"
                         : ramses_esp::hrc_poll_result_to_string(task->result));
        last_poll_result_ = task->result;
        last_poll_paused_ = task->paused;
        poll_status_published_ = true;
      }
    }
#endif
    for (size_t i = 0; i < ORCON_FIELD_COUNT; ++i)
      if (fresh_[i] && uint32_t(now - updated_[i]) >= stale_after_) {
        fresh_[i] = false;
        if (sensors_[i]) sensors_[i]->publish_state(NAN);
      }
  }
 protected:
  virtual uint32_t now_() const { return millis(); }
  bool matches(const ramses_esp::RamsesMessage &msg) const override {
    if (device_address_.dev_class == 32 && msg.opcode[0] == 0x31 &&
        (msg.opcode[1] == 0xD9 || msg.opcode[1] == 0xDA))
      return ramses_esp::hrc_status_matches(msg, device_address_, local_) &&
             (msg.type == ramses_esp::RAMSES_MSG_I || accept_rp_);
    return orcon_route(msg, device_address_, unit_, local_, accept_rp_);
  }
  void handle_message(const ramses_esp::RamsesMessage &msg) override {
#ifdef USE_BINARY_SENSOR
    if (ramses_esp::hrc_status_matches(msg, device_address_, local_)) {
      last_status_ms_ = now_();
      if (!link_alive_) {
        link_alive_ = true;
        if (radio_link_)
          radio_link_->publish_state(true);
      }
    }
#endif
    auto values = decode_orcon(msg);
    for (size_t i = 0; i < ORCON_FIELD_COUNT; ++i)
      if (sensors_[i] && values.present[i]) {
        sensors_[i]->publish_state(values.values[i]);
        fresh_[i] = !std::isnan(values.values[i]);
        updated_[i] = now_();
      }
  }
  ramses_esp::RamsesAddress unit_, local_;
  uint32_t poll_interval_ms_{0};
  uint32_t poll_timeout_ms_{10000};
  uint32_t poll_startup_delay_ms_{10000};
  uint32_t link_timeout_ms_{300000};
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *radio_link_{nullptr};
  bool link_alive_{false};
  uint32_t last_status_ms_{0};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *poll_status_{nullptr};
  bool poll_status_published_{false};
  bool last_poll_paused_{false};
  ramses_esp::HrcPollResult last_poll_result_{ramses_esp::HrcPollResult::IDLE};
#endif
  bool accept_rp_{false};
  uint32_t stale_after_{600000};
  std::array<sensor::Sensor *, ORCON_FIELD_COUNT> sensors_{};
  std::array<uint32_t, ORCON_FIELD_COUNT> updated_{};
  std::array<bool, ORCON_FIELD_COUNT> fresh_{};
};
} // namespace esphome::ramses_devices
#endif

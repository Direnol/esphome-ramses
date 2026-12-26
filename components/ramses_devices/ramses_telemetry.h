#pragma once
#include "esphome/core/defines.h"
#ifdef USE_SENSOR
#include "co2_diagnostics.h"
#include "components/ramses_esp/ramses_hrc.h"
#include "components/ramses_esp/ramses_poller.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/core/log.h"
#include "orcon_telemetry.h"
#include "ramses_entity.h"
#include <memory>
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
  void set_co2_debug(bool value) { co2_debug_ = value; }
  void enable_co2_diagnostics() {
    co2_diagnostics_.reset(new Co2Diagnostics());
  }
  void set_diagnostic_hub(const std::string &value) { diagnostic_hub_ = value; }
  void set_passive_only(bool value) { passive_only_ = value; }
  void set_co2_number(uint8_t index, sensor::Sensor *sensor) {
    diagnostic_numbers_[index] = sensor;
  }
#ifdef USE_TEXT_SENSOR
  void set_co2_text(uint8_t index, text_sensor::TextSensor *sensor) {
    diagnostic_texts_[index] = sensor;
  }
#endif
  void setup() override {
    setup_base();
    if (co2_diagnostics_) {
      co2_diagnostics_->clock(now_());
      ESP_LOGI("orcon_1298",
               "hub=%s source=%s unit=%s passive_only=%s accept_rp=%s "
               "stale_after_ms=%lu",
               diagnostic_hub_.c_str(), device_address_.to_string().c_str(),
               unit_.to_string().c_str(), passive_only_ ? "true" : "false",
               accept_rp_ ? "true" : "false", (unsigned long)stale_after_);
      publish_diagnostics_();
    }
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
    if (co2_diagnostics_) {
      auto time = co2_diagnostics_->clock(now);
      if (uint32_t(now - diagnostic_age_update_) >= 60000) {
        diagnostic_age_update_ = now;
        co2_diagnostics_->age(time);
        publish_diagnostics_();
      }
    }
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
        if (sensors_[i]) {
          sensors_[i]->publish_state(NAN);
          if (i == size_t(OrconField::CO2))
            diagnostic_publication_(NAN, true, now_());
        }
      }
  }
 protected:
  virtual uint32_t now_() const { return millis(); }
  void process_message(const ramses_esp::RamsesMessage &msg) override {
    auto route =
        orcon_route_result(msg, device_address_, unit_, local_, accept_rp_);
    bool accepted = (msg.opcode[0] == 0x12 && msg.opcode[1] == 0x98)
                        ? route == OrconRouteResult::ACCEPTED
                        : matches(msg);
    bool observe =
        co2_diagnostics_ && msg.opcode[0] == 0x12 && msg.opcode[1] == 0x98 &&
        (msg.fields & RAMSES_F_ADDR0) &&
        ramses_esp::RamsesAddress::from_bytes(msg.addr[0]) == device_address_;
    if (!accepted && !observe)
      return;
    auto values = decode_orcon(msg);
    if (observe) {
      auto time = co2_diagnostics_->clock(now_());
      co2_diagnostics_->observe(msg, route, values, time);
      const char *verbs[] = {"RQ", "I", "W", "RP"};
      auto flags =
          msg.fields & (RAMSES_F_ADDR0 | RAMSES_F_ADDR1 | RAMSES_F_ADDR2);
      auto destination =
          (msg.fields & RAMSES_F_ADDR1)
              ? ramses_esp::RamsesAddress::from_bytes(msg.addr[1]).to_string()
          : flags == (RAMSES_F_ADDR0 | RAMSES_F_ADDR2) &&
                  ramses_esp::RamsesAddress::from_bytes(msg.addr[2]) ==
                      device_address_
              ? "self"
              : "unknown";
      diagnostic_context_ =
          "verb=" +
          std::string(unsigned(msg.type) < 4 ? verbs[msg.type] : "unknown") +
          " destination=" + destination +
          " payload=" + co2_diagnostics_->texts[0] + " rx_raw=" +
          ((msg.rx_fields & RAMSES_F_RSSI) ? std::to_string(msg.rssi)
                                           : "unknown");
      if (co2_debug_)
        ESP_LOGD("orcon_1298",
                 "hub=%s source=%s %s result=%s valid_age_s=%.3f "
                 "stale_after_ms=%lu ppm=%.0f",
                 diagnostic_hub_.c_str(), device_address_.to_string().c_str(),
                 diagnostic_context_.c_str(),
                 co2_diagnostics_->texts[1].c_str(),
                 co2_diagnostics_->numbers[2], (unsigned long)stale_after_,
                 values.values[0]);
    }
    if (accepted)
      handle_values_(msg, values);
    if (observe)
      publish_diagnostics_();
  }
  void diagnostic_publication_(float value, bool stale,
                               uint32_t publication_ms) {
    if (!co2_diagnostics_)
      return;
    auto now = co2_diagnostics_->clock(publication_ms);
    co2_diagnostics_->age(now);
    float previous_age = co2_diagnostics_->numbers[2];
    auto transition = co2_diagnostics_->publication(value, now, stale);
    if (transition)
      ESP_LOGI("orcon_1298",
               "hub=%s source=%s transition=%s uptime_s=%.3f valid_age_s=%.3f "
               "stale_after_ms=%lu ppm=%.0f %s result=%s",
               diagnostic_hub_.c_str(), device_address_.to_string().c_str(),
               transition, double(now) / 1000, previous_age,
               (unsigned long)stale_after_, value, diagnostic_context_.c_str(),
               co2_diagnostics_->texts[1].c_str());
    publish_diagnostics_();
  }
  void publish_diagnostics_() {
    if (!co2_diagnostics_)
      return;
    for (size_t i = 0; i < diagnostic_numbers_.size(); ++i)
      if (diagnostic_numbers_[i]) {
        float value = co2_diagnostics_->numbers[i];
        auto sensor = diagnostic_numbers_[i];
        if (!sensor->has_state() ||
            !(sensor->state == value ||
              (std::isnan(sensor->state) && std::isnan(value))))
          sensor->publish_state(value);
      }
#ifdef USE_TEXT_SENSOR
    for (size_t i = 0; i < diagnostic_texts_.size(); ++i)
      if (diagnostic_texts_[i] &&
          (!diagnostic_texts_[i]->has_state() ||
           diagnostic_texts_[i]->state != co2_diagnostics_->texts[i]))
        diagnostic_texts_[i]->publish_state(co2_diagnostics_->texts[i]);
#endif
  }
  bool matches(const ramses_esp::RamsesMessage &msg) const override {
    if (device_address_.dev_class == 32 && msg.opcode[0] == 0x31 &&
        (msg.opcode[1] == 0xD9 || msg.opcode[1] == 0xDA))
      return ramses_esp::hrc_status_matches(msg, device_address_, local_) &&
             (msg.type == ramses_esp::RAMSES_MSG_I || accept_rp_);
    return orcon_route(msg, device_address_, unit_, local_, accept_rp_);
  }
  void handle_message(const ramses_esp::RamsesMessage &msg) override {
    handle_values_(msg, decode_orcon(msg));
  }
  void handle_values_(const ramses_esp::RamsesMessage &msg,
                      const OrconValues &values) {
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
    for (size_t i = 0; i < ORCON_FIELD_COUNT; ++i)
      if (sensors_[i] && values.present[i]) {
        sensors_[i]->publish_state(values.values[i]);
        fresh_[i] = !std::isnan(values.values[i]);
        updated_[i] = now_();
        if (i == size_t(OrconField::CO2) && msg.opcode[0] == 0x12 &&
            msg.opcode[1] == 0x98)
          diagnostic_publication_(values.values[i], false, updated_[i]);
      }
  }
  std::unique_ptr<Co2Diagnostics> co2_diagnostics_;
  std::array<sensor::Sensor *, size_t(Co2Number::COUNT)> diagnostic_numbers_{};
#ifdef USE_TEXT_SENSOR
  std::array<text_sensor::TextSensor *, size_t(Co2Text::COUNT)>
      diagnostic_texts_{};
#endif
  std::string diagnostic_hub_, diagnostic_context_;
  uint32_t diagnostic_age_update_{0};
  bool passive_only_{true};
  bool co2_debug_{false};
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

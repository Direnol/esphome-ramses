#pragma once
#include "esphome/core/defines.h"
#ifdef USE_RAMSES_ORCON_PANEL
#include "esphome/components/button/button.h"
#include "esphome/components/select/select.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/application.h"
#include "orcon_state.h"
#include "ramses_entity.h"
#ifdef USE_RAMSES_ORCON_EVENTS
#include "esphome/components/api/custom_api_device.h"
#endif
namespace esphome::ramses_devices {
class OrconPanel;
class OrconPanelSelect : public select::Select {
public:
  void set_panel(OrconPanel *panel, bool scope) {
    panel_ = panel;
    scope_ = scope;
  }

protected:
  void control(const std::string &value) override;
  OrconPanel *panel_{nullptr};
  bool scope_{false};
};
class OrconPanelButton : public button::Button {
public:
  void set_panel(OrconPanel *panel, int action) {
    panel_ = panel;
    action_ = action;
  }

protected:
  void press_action() override;
  OrconPanel *panel_{nullptr};
  int action_{0};
};
class OrconPanel : public Component,
                   public RamsesEntityBase
#ifdef USE_RAMSES_ORCON_EVENTS
    ,
                   public api::CustomAPIDevice
#endif
{
public:
  void set_remote(const std::string &id) {
    state_.remote = RamsesAddress::from_string(id);
  }
  void set_self_commands(bool value) { state_.self_commands = value; }
  void add_known(const std::string &id) {
    state_.known.push_back(RamsesAddress::from_string(id));
  }
  void set_mode(OrconPanelSelect *value) { mode_ = value; }
  void set_scope_select(OrconPanelSelect *value) { scope_ = value; }
  void set_journal(int index, text_sensor::TextSensor *value) {
    journals_[index] = value;
  }
  void add_probe(const std::string &target, const std::string &source,
                 text_sensor::TextSensor *result) {
    state_.local_sources.push_back(RamsesAddress::from_string(source));
    probes_.push_back({RamsesAddress::from_string(target),
                       RamsesAddress::from_string(source), result});
  }
  void probe(size_t index) {
    if (probe_active_ || index >= probes_.size())
      return;
    probe_index_ = index;
    probe_step_ = 0;
    probe_active_ = true;
    probe_log_.clear();
    probe_due_ = millis();
    probe_waiting_ = false;
    probe_reply_ = false;
  }
  void setup() override {
    state_.unit = device_address_;
    if (parent_)
      state_.local_sources.push_back(parent_->get_gateway_address());
    state_.send = [this](const RamsesMessage &msg) {
      return parent_ && parent_->send_message(msg);
    };
    setup_base();
    if (parent_)
      parent_->add_polling_pause_callback([this]() { return probe_active_; });
    if (scope_)
      scope_->publish_state("off");
  }
  void loop() override {
    auto now = millis();
    state_.tick(now);
    if (probe_active_ && int32_t(now - probe_due_) >= 0) {
      auto &probe = probes_[probe_index_];
      if (probe_waiting_) {
        probe_log_ += std::string(probe_reply_ ? "RP " : "timeout ") +
                      probe_summary_ + "; ";
        if (probe.result)
          probe.result->publish_state(probe_log_);
        ++probe_step_;
        probe_waiting_ = false;
        if (probe_step_ == 3)
          probe_active_ = false;
      }
      if (probe_active_ && parent_ && !parent_->is_paused() &&
          !parent_->poller().is_tcp_client_connected()) {
        static const uint16_t codes[] = {0x10E0, 0x1298, 0x12A0};
        auto msg = ramses_esp::RamsesMessageBuilder::query()
                       .from(probe.source)
                       .to(probe.target)
                       .opcode(codes[probe_step_])
                       .payload({0})
                       .build();
        probe_summary_ = orcon_hex(msg.opcode, 2);
        if (!parent_->send_message(msg)) {
          if (probe.result)
            probe.result->publish_state("queue error " + probe_summary_);
          probe_active_ = false;
        } else {
          probe_waiting_ = true;
          probe_reply_ = false;
          probe_due_ = now + 6000;
          probe_sent_at_ = now;
          if (probe.result)
            probe.result->publish_state(probe_log_ + "waiting " +
                                        probe_summary_);
        }
      }
    }
    publish_();
  }
  void command(int mode, bool timer) {
    state_.command(mode, timer, millis());
    publish_();
  }
  void scope(const std::string &scope) {
    state_.scope(scope, millis());
    publish_();
  }

protected:
  bool matches(const RamsesMessage &) const override { return true; }
  void handle_message(const RamsesMessage &msg) override {
    if (probe_active_ && probe_waiting_) {
      auto &probe = probes_[probe_index_];
      if (orcon_probe_reply(msg, probe.target, probe.source,
                            probe_summary_.substr(0, 4), probe_sent_at_,
                            millis())) {
        probe_reply_ = true;
        auto values = decode_orcon(msg);
        if (values.present[0] && !std::isnan(values.values[0]))
          probe_summary_ = orcon_hex(msg.opcode, 2) +
                           " CO2=" + orcon_number(values.values[0]) + " ppm";
        if (probes_[probe_index_].result)
          probes_[probe_index_].result->publish_state(probe_log_ + "RP " +
                                                      probe_summary_);
      }
    }
    auto event = state_.receive(msg, millis());
    publish_();
#ifdef USE_RAMSES_ORCON_EVENTS
    if (!event.empty() && api::global_api_server &&
        api::global_api_server->is_connected_with_state_subscription()) {
      event["gateway"] = App.get_name().c_str();
      fire_homeassistant_event("esphome.ramses_rx", event);
    }
#endif
  }
  void publish_() {
    if (scope_ && scope_->current_option() != state_.rx_scope)
      scope_->publish_state(state_.rx_scope);
    if (mode_ && state_.actual.mode >= 0) {
      auto value = state_.actual.mode == 0 ? std::string("0 (status only)")
                   : state_.actual.mode == 4
                       ? std::string("Auto")
                       : orcon_mode_name(state_.actual.mode);
      if (mode_->current_option() != value)
        mode_->publish_state(value);
    }
    const std::string *values[] = {&state_.last_command,
                                   &state_.last_passive_command,
                                   &state_.last_passive_rx};
    for (size_t i = 0; i < 3; ++i)
      if (journals_[i] && !values[i]->empty() &&
          journals_[i]->state != *values[i])
        journals_[i]->publish_state(*values[i]);
  }
  struct Probe {
    RamsesAddress target, source;
    text_sensor::TextSensor *result;
  };
  std::vector<Probe> probes_;
  size_t probe_index_{0};
  uint8_t probe_step_{0};
  uint32_t probe_due_{0}, probe_sent_at_{0};
  bool probe_active_{false}, probe_waiting_{false}, probe_reply_{false};
  std::string probe_summary_, probe_log_;
  OrconState state_;
  OrconPanelSelect *mode_{nullptr}, *scope_{nullptr};
  std::array<text_sensor::TextSensor *, 3> journals_{};
};
inline void OrconPanelSelect::control(const std::string &value) {
  if (!panel_)
    return;
  if (scope_)
    panel_->scope(value);
  else if (value == "Auto")
    panel_->command(4, false);
  else if (value == "1" || value == "2" || value == "3")
    panel_->command(value[0] - '0', false);
}
inline void OrconPanelButton::press_action() {
  if (!panel_)
    return;
  if (action_ >= 100)
    panel_->probe(action_ - 100);
  else if (action_ == 10)
    panel_->scope("all");
  else
    panel_->command(action_, true);
}
} // namespace esphome::ramses_devices
#endif

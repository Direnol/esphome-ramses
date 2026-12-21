#include "ramses_fan.h"
#include "orcon_profile.h"
#include "esphome/core/defines.h"

#ifdef USE_FAN

#include "esphome/core/log.h"
#include <algorithm>

#ifdef USE_ESP_IDF
#include "components/ramses_esp/ramses_esp.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include <esp_efuse.h>
#include <esp_mac.h>
#endif

namespace esphome {
namespace ramses_devices {

static const char *const TAG = "ramses_fan";

// ----------------------------------------------------------------
// Chip-ID derived address
// ----------------------------------------------------------------
ramses_esp::RamsesAddress RamsesFan::derive_remote_from_chip_id() const {
#ifdef USE_ESP_IDF
  uint8_t mac[6] = {};
  esp_efuse_mac_get_default(mac);
  // Lower 22 bits of the 6-byte MAC give a stable per-board unique ID
  uint32_t chip_id =
      ((uint32_t)mac[3] << 16) | ((uint32_t)mac[4] << 8) | mac[5];
  chip_id &= 0x3FFFFF;
  // Device class 37 (HVAC display switch / DIS) is the canonical virtual remote
  // class
  return ramses_esp::RamsesAddress{
      .dev_class = 37,
      .id = chip_id,
      .is_valid = true,
  };
#else
  // Native test builds: fall back to a deterministic fixture address
  return ramses_esp::RamsesAddress{
      .dev_class = 37,
      .id = 0x022034, // 37:140340
      .is_valid = true,
  };
#endif
}

// ----------------------------------------------------------------
// NVS Persistence
// ----------------------------------------------------------------
void RamsesFan::load_preferences() {
#ifdef USE_ESP_IDF
  // Hash is derived from the entity name so each fan instance has its own slot
  uint32_t hash_dev =
      fnv1_hash(std::string("ramses_fan_dev_") + this->get_name());
  uint32_t hash_rem =
      fnv1_hash(std::string("ramses_fan_rem_") + this->get_name());
  this->pref_device_addr_ =
      global_preferences->make_preference<uint32_t>(hash_dev, true);
  this->pref_remote_addr_ =
      global_preferences->make_preference<uint32_t>(hash_rem, true);

  // Load device address from NVS (only when not overridden by YAML)
  uint32_t stored_dev = 0;
  if (this->pref_device_addr_.load(&stored_dev) && stored_dev != 0) {
    ramses_esp::RamsesAddress nvs_dev = u32_to_addr(stored_dev);
    if (!this->device_address_from_yaml_.is_valid) {
      this->device_address_ = nvs_dev;
      ESP_LOGI(TAG, "Loaded device address from NVS: %s",
               nvs_dev.to_string().c_str());
    } else if (!(this->device_address_from_yaml_ == nvs_dev)) {
      ESP_LOGW(TAG,
               "NVS device address (%s) differs from YAML (%s); using YAML",
               nvs_dev.to_string().c_str(),
               this->device_address_from_yaml_.to_string().c_str());
    }
  }

  // Load remote address from NVS (only when not overridden by YAML)
  uint32_t stored_rem = 0;
  if (this->pref_remote_addr_.load(&stored_rem) && stored_rem != 0) {
    ramses_esp::RamsesAddress nvs_rem = u32_to_addr(stored_rem);
    if (!this->remote_address_from_yaml_.is_valid) {
      this->remote_address_ = nvs_rem;
      ESP_LOGI(TAG, "Loaded remote address from NVS: %s",
               nvs_rem.to_string().c_str());
    } else if (!(this->remote_address_from_yaml_ == nvs_rem)) {
      ESP_LOGW(TAG,
               "NVS remote address (%s) differs from YAML (%s); using YAML",
               nvs_rem.to_string().c_str(),
               this->remote_address_from_yaml_.to_string().c_str());
    }
  }
#endif
}

void RamsesFan::save_device_address() {
#ifdef USE_ESP_IDF
  uint32_t v = addr_to_u32(this->device_address_);
  this->pref_device_addr_.save(&v);
  global_preferences->sync();
  ESP_LOGI(TAG, "Saved device address to NVS: %s",
           this->device_address_.to_string().c_str());
#endif
}

void RamsesFan::save_remote_address() {
#ifdef USE_ESP_IDF
  uint32_t v = addr_to_u32(this->remote_address_);
  this->pref_remote_addr_.save(&v);
  global_preferences->sync();
  ESP_LOGI(TAG, "Saved remote address to NVS: %s",
           this->remote_address_.to_string().c_str());
#endif
}

// ----------------------------------------------------------------
// Component lifecycle
// ----------------------------------------------------------------
void RamsesFan::setup() {
  if (this->profile_vmn_15lf01_)
    this->set_supported_preset_modes({"auto", "low", "medium", "high"});
  else
    this->set_supported_preset_modes(
        {"auto", "low", "medium", "high", "boost", "away"});

  // Ensure a stable remote address exists before we ever transmit
  if (!this->remote_address_.is_valid) {
    this->remote_address_ = this->derive_remote_from_chip_id();
    ESP_LOGI(TAG, "Derived virtual remote address from chip ID: %s",
             this->remote_address_.to_string().c_str());
  }

  // Load NVS state (may override the chip-ID address if a pairing was
  // previously completed)
  this->load_preferences();

  // Publish initial state so entity is immediately available in HA
  this->state = true;
  this->speed = 33;
  this->set_preset_mode_("low");
  this->publish_state();

  this->setup_base();
#ifdef USE_ESP_IDF
  if (this->parent_ != nullptr)
    this->parent_->add_polling_pause_callback(
        [this]() { return this->is_pairing(); });
  if (this->parent_ != nullptr && this->device_address_.is_valid) {
    this->parent_->register_polled_device(this->device_address_,
                                          ramses_esp::PollerDeviceType::FAN);
  }
#endif
}

void RamsesFan::loop() {
  if (!this->pairing_active_)
    return;

  uint32_t now = millis();
  if (now - this->pairing_start_time_ >= this->pairing_timeout_ms_) {
    this->stop_pairing();
    ESP_LOGW(TAG, "Ventilation pairing timed out after %u ms",
             (unsigned int)this->pairing_timeout_ms_);
    return;
  }

  if (this->pairing_stage_ != 0) {
    if (now - this->pairing_stage_time_ < 100)
      return;
    auto sender = this->get_effective_sender_address();
    auto msg = this->pairing_stage_ == 1
        ? orcon_identity(sender, this->device_address_)
        : ramses_esp::RamsesMessageBuilder::info().from(sender).addr2(sender)
              .opcode(0x1060).payload({0x00, 0xFF, 0x01}).build();
    if (!this->enqueue_message_(msg)) {
      ESP_LOGW(TAG, "Pairing follow-up queue full; pairing stopped");
      this->stop_pairing();
      return;
    }
    this->pairing_stage_time_ = now;
    if (++this->pairing_stage_ > 2) {
      this->stop_pairing();
      ESP_LOGI(TAG, "Pairing follow-ups queued; verify operation on the unit");
    }
    return;
  }

  // Broadcast 1FC9 Offer every 1000 ms during pairing mode
  if (now - this->last_offer_time_ > 1000) {
    this->last_offer_time_ = now;
    {
      ramses_esp::RamsesAddress sender = this->get_effective_sender_address();
      ramses_esp::RamsesMessage offer =
          this->scheme_ == ramses_esp::HvacScheme::ORCON
              ? orcon_offer(sender, this->pairing_offer_broadcast_)
              : ramses_esp::BindingPayload::encode_offer(sender, this->scheme_);
      ESP_LOGI(TAG, "Broadcasting 1FC9 Pairing Offer from Remote %s...",
               sender.to_string().c_str());
      if (!this->enqueue_message_(offer))
        ESP_LOGW(TAG, "Pairing offer queue full");
    }
  }
}

// ----------------------------------------------------------------
// Pairing control
// ----------------------------------------------------------------
void RamsesFan::start_pairing(uint32_t timeout_ms) {
  if (this->scheme_ == ramses_esp::HvacScheme::ORCON &&
      (!this->device_address_.is_valid ||
       this->device_address_ == this->get_effective_sender_address())) {
    ESP_LOGW(TAG, "Orcon pairing requires a selected unit and a separate remote address");
    return;
  }
  this->pairing_stage_ = 0;
  this->pairing_active_ = true;
  this->pairing_start_time_ = millis();
  this->pairing_timeout_ms_ = timeout_ms;
  this->last_offer_time_ = 0;

  ESP_LOGI(TAG,
           "Starting pairing mode (%u s)... Press pair/prog button on your fan "
           "unit now.",
           (unsigned int)(timeout_ms / 1000));
}

void RamsesFan::stop_pairing() {
  this->pairing_active_ = false;
  this->pairing_stage_ = 0;
  ESP_LOGI(TAG, "Ventilation pairing mode ended.");
}

ramses_esp::RamsesAddress RamsesFan::get_effective_sender_address() const {
  if (this->remote_address_.is_valid) {
    return this->remote_address_;
  }
  return this->derive_remote_from_chip_id();
}

static int preset_to_speed_percent(ramses_esp::FanPresetMode mode) {
  switch (mode) {
  case ramses_esp::FanPresetMode::OFF:
    return 0;
  case ramses_esp::FanPresetMode::AWAY:
    return 15;
  case ramses_esp::FanPresetMode::LOW:
    return 33;
  case ramses_esp::FanPresetMode::AUTO:
    return 50;
  case ramses_esp::FanPresetMode::MEDIUM:
    return 66;
  case ramses_esp::FanPresetMode::HIGH:
  case ramses_esp::FanPresetMode::BOOST:
    return 100;
  default:
    return 0;
  }
}

void RamsesFan::apply_preset_state_(ramses_esp::FanPresetMode mode,
                                    int speed_percent) {
  this->set_preset_mode_(ramses_esp::fan_preset_to_string(mode));
  this->state = (mode != ramses_esp::FanPresetMode::OFF &&
                 mode != ramses_esp::FanPresetMode::AWAY);
  this->speed = speed_percent;
  this->publish_state();
}

// ----------------------------------------------------------------
// Fan entity
// ----------------------------------------------------------------
fan::FanTraits RamsesFan::get_traits() {
  fan::FanTraits traits;
  traits.set_speed(true);
  traits.set_supported_speed_count(100);
  return traits;
}

void RamsesFan::handle_message(const ramses_esp::RamsesMessage &msg) {
  uint16_t opcode = ((uint16_t)msg.opcode[0] << 8) | msg.opcode[1];

  // Handle 1FC9 Binding Handshake when pairing is active
  if (this->pairing_active_ && opcode == 0x1FC9) {
    if (millis() - this->pairing_start_time_ >= this->pairing_timeout_ms_) {
      this->stop_pairing();
      return;
    }
    if (this->pairing_stage_ != 0)
      return;
    if (msg.type == ramses_esp::RAMSES_MSG_W) {
      ramses_esp::RamsesAddress target =
          ramses_esp::RamsesAddress::from_bytes(msg.addr[1]);
      ramses_esp::RamsesAddress sender = this->get_effective_sender_address();

      bool orcon = this->scheme_ == ramses_esp::HvacScheme::ORCON;
      if (target == sender && (!orcon || orcon_accept(msg, sender, this->device_address_))) {
        ramses_esp::RamsesAddress fan_addr =
            ramses_esp::RamsesAddress::from_bytes(msg.addr[0]);
        ESP_LOGI(TAG,
                 "Received 1FC9 Accept from Fan Unit %s! Confirming pairing...",
                 fan_addr.to_string().c_str());

        auto confirm = ramses_esp::BindingPayload::encode_confirm(sender, fan_addr);
        if (!this->enqueue_message_(confirm)) {
          ESP_LOGW(TAG, "Pairing confirmation queue full; pairing stopped");
          this->stop_pairing();
          return;
        }
        if (!this->device_address_from_yaml_.is_valid) {
          this->device_address_ = fan_addr;
          this->save_device_address();
        }
        this->save_remote_address();
        if (orcon && this->profile_vmn_15lf01_) {
          this->pairing_stage_ = 1;
          this->pairing_stage_time_ = millis();
        } else {
          this->stop_pairing();
        }
        ESP_LOGI(TAG, "Binding accept received from %s; confirmation queued (RF result unverified)",
                 fan_addr.to_string().c_str());
        return;
      }
    }
  }

  // 22F1 commands are sent by the *remote* to the fan unit, so we accept them
  // from either the configured device address or the remote address.
  bool from_device = address_matches(this->device_address_, msg);
  bool from_remote = address_matches(this->remote_address_, msg);
  bool src_is_device = !this->device_address_.is_valid ||
                       ((msg.fields & RAMSES_F_ADDR0) &&
                        ramses_esp::RamsesAddress::from_bytes(msg.addr[0]) ==
                            this->device_address_);

  if (opcode == 0x22F1 && (from_device || from_remote)) {
    auto dec = ramses_esp::FanStatePayload::decode(msg.payload, msg.n_payload,
                                                   this->scheme_);
    if (dec.has_value()) {
      this->apply_preset_state_(dec->preset_mode, dec->speed_percent);
    }
  } else if (!from_device) {
    return;
  } else if (opcode == 0x31D9 && src_is_device) {
    // 31D9 reports the unit's active mode/status (essential for 31D9-only
    // fans such as Orcon VMC-15RPS34 that never emit 31DA, and keeps state
    // synced with non-cloned physical remotes). Ignore 2-byte bypass-only
    // frames (preset_mode == UNKNOWN).
    auto dec = ramses_esp::HvacFanInfoPayload::decode(
        msg.payload, msg.n_payload, this->scheme_);
    if (dec.has_value() &&
        dec->preset_mode != ramses_esp::FanPresetMode::UNKNOWN) {
      this->apply_preset_state_(dec->preset_mode,
                                preset_to_speed_percent(dec->preset_mode));
    }
  } else if (opcode == 0x31DA) {
    // 31DA reports motor feedback / actual airflow (not commanded preset).
    // Do not update the fan entity state from it — state comes from 22F1 only.
    // Sensor-level values (temperatures, bypass %, etc.) are handled by
    // RamsesSensor entities that share this same subscription.
  }
}

void RamsesFan::control(const fan::FanCall &call) {
  ramses_esp::FanPresetMode target_mode = ramses_esp::FanPresetMode::AUTO;

  if (call.has_preset_mode()) {
    std::string pm = call.get_preset_mode();
    std::transform(pm.begin(), pm.end(), pm.begin(), ::tolower);
    if (pm == "low")
      target_mode = ramses_esp::FanPresetMode::LOW;
    else if (pm == "medium" || pm == "med")
      target_mode = ramses_esp::FanPresetMode::MEDIUM;
    else if (pm == "high")
      target_mode = ramses_esp::FanPresetMode::HIGH;
    else if (pm == "boost")
      target_mode = ramses_esp::FanPresetMode::BOOST;
    else if (pm == "away")
      target_mode = ramses_esp::FanPresetMode::AWAY;
    else if (pm == "auto")
      target_mode = ramses_esp::FanPresetMode::AUTO;
    else if (pm == "off")
      target_mode = ramses_esp::FanPresetMode::OFF;
  } else if (call.get_speed().has_value()) {
    int sp = *call.get_speed();
    if (sp == 0)
      target_mode = ramses_esp::FanPresetMode::OFF;
    else if (sp <= 33)
      target_mode = ramses_esp::FanPresetMode::LOW;
    else if (sp <= 66)
      target_mode = ramses_esp::FanPresetMode::MEDIUM;
    else
      target_mode = ramses_esp::FanPresetMode::HIGH;
  } else if (call.get_state().has_value()) {
    if (!*call.get_state()) {
      target_mode = ramses_esp::FanPresetMode::OFF;
    } else {
      target_mode = ramses_esp::FanPresetMode::LOW;
    }
  }

  if (this->profile_vmn_15lf01_ &&
      target_mode != ramses_esp::FanPresetMode::LOW &&
      target_mode != ramses_esp::FanPresetMode::MEDIUM &&
      target_mode != ramses_esp::FanPresetMode::HIGH &&
      target_mode != ramses_esp::FanPresetMode::AUTO) {
    ESP_LOGW(TAG, "VMN-15LF01 supports low, medium, high and auto commands");
    return;
  }
  this->set_preset_mode_(ramses_esp::fan_preset_to_string(target_mode));
  this->state = (target_mode != ramses_esp::FanPresetMode::OFF);
  if (target_mode == ramses_esp::FanPresetMode::LOW)
    this->speed = 33;
  else if (target_mode == ramses_esp::FanPresetMode::MEDIUM)
    this->speed = 66;
  else if (target_mode == ramses_esp::FanPresetMode::HIGH ||
           target_mode == ramses_esp::FanPresetMode::BOOST)
    this->speed = 100;
  else if (target_mode == ramses_esp::FanPresetMode::OFF)
    this->speed = 0;

  ramses_esp::RamsesAddress sender = this->get_effective_sender_address();
  ramses_esp::RamsesMessage msg = ramses_esp::FanStatePayload::encode_write(
      sender, this->device_address_, target_mode, this->scheme_);

  if (this->profile_vmn_15lf01_)
    msg = orcon_command(sender, this->device_address_, target_mode, this->command_self_);
  else if (this->command_self_) {
    msg.fields &= ~RAMSES_F_ADDR1;
    msg.fields |= RAMSES_F_ADDR2;
    sender.to_bytes(msg.addr[2]);
  }
  if (!this->enqueue_message_(msg))
    ESP_LOGW(TAG, "Fan command queue full");
  this->publish_state();
}

bool RamsesFan::enqueue_message_(const ramses_esp::RamsesMessage &msg) {
#ifdef USE_ESP_IDF
  return this->parent_ != nullptr && this->parent_->send_message(msg);
#else
  return false;
#endif
}

} // namespace ramses_devices
} // namespace esphome

#endif // USE_FAN

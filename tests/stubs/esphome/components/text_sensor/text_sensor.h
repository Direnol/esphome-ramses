#pragma once
#include <string>
namespace esphome::text_sensor {
class TextSensor {
public:
  virtual ~TextSensor() = default;
  virtual void publish_state(const std::string &value) {
    state = value;
    seen_ = true;
  }
  bool has_state() const { return seen_; }
  std::string state;

private:
  bool seen_{false};
};
} // namespace esphome::text_sensor

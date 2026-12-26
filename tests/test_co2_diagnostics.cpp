#include "components/ramses_devices/ramses_telemetry.h"
#include <cassert>
#include <vector>
using namespace esphome::ramses_devices;
using namespace esphome::ramses_esp;
struct Number : esphome::sensor::Sensor {
  std::vector<float> history;
  void publish_state(float value) override {
    history.push_back(value);
    Sensor::publish_state(value);
  }
};
struct Group : RamsesTelemetry {
  uint32_t now{0};
  Number co2, rx;
  std::array<Number, size_t(Co2Number::COUNT)> metrics;
  std::array<esphome::text_sensor::TextSensor, size_t(Co2Text::COUNT)> text;
  Group(const char *id = "37:021756", bool diagnostic = true,
        uint32_t stale = 1800000) {
    set_device_address(id);
    set_unit("32:136559");
    set_stale_after(stale);
    set_field(0, &co2);
    set_field(size_t(OrconField::RX_RAW), &rx);
    if (diagnostic) {
      enable_co2_diagnostics();
      for (size_t i = 0; i < metrics.size(); ++i)
        set_co2_number(i, &metrics[i]);
      for (size_t i = 0; i < text.size(); ++i)
        set_co2_text(i, &text[i]);
    }
    setup();
  }
  float number(Co2Number i) { return metrics[size_t(i)].state; }
  std::string result(Co2Text i) { return text[size_t(i)].state; }
  uint32_t now_() const override { return now; }
};
RamsesMessage parse(const char *line) {
  RamsesMessage msg;
  assert(msg.from_hgi80(line));
  return msg;
}
int main() {
  auto room = parse("092  I --- 37:021756 --:------ 37:021756 1298 003 000215");
  auto living =
      parse("065  I --- 37:021761 --:------ 37:021761 1298 003 00026A");
  auto probe =
      parse("065 RP --- 37:021761 18:000730 --:------ 1298 003 0001FA");
  auto other = parse(
      "063  I --- 37:021756 --:------ 37:021756 31E0 008 0000000001001E00");
  Group bed, lounge("37:021761"), second_hub;
  assert(bed.result(Co2Text::STATUS) == "never_seen" &&
         std::isnan(bed.number(Co2Number::VALID_AGE)));
  bed.on_message(room);
  lounge.on_message(living);
  assert(bed.co2.state == 533 && lounge.co2.state == 618 &&
         !second_hub.co2.has_state());
  lounge.now = 1000;
  lounge.on_message(probe);
  assert(lounge.co2.state == 618 && lounge.number(Co2Number::LAST_VALID) == 0 &&
         lounge.number(Co2Number::REJECTED_COUNT) == 1);
  assert(lounge.result(Co2Text::LAST_RESULT) == "rejected_rp");
  for (uint32_t time = 288000; time < 1800000; time += 288000) {
    bed.now = time;
    bed.on_message(other);
    bed.loop();
    assert(bed.co2.state == 533);
    assert(bed.number(Co2Number::LAST_RX) == 0);
  }
  bed.now = 1800000;
  bed.loop();
  assert(std::isnan(bed.co2.state));
  assert(bed.number(Co2Number::STALE_COUNT) == 1 &&
         bed.result(Co2Text::STATUS) == "stale");
  auto unknown = bed.result(Co2Text::LAST_UNKNOWN);
  bed.now = 1900000;
  bed.loop();
  assert(bed.number(Co2Number::STALE_COUNT) == 1);
  assert(std::count_if(bed.co2.history.begin(), bed.co2.history.end(),
                       [](float v) { return std::isnan(v); }) == 1);
  bed.now = 2520000;
  bed.on_message(room);
  assert(bed.number(Co2Number::VALID_INTERVAL) == 2520 &&
         bed.number(Co2Number::LAST_GAP) == 720);
  assert(bed.result(Co2Text::LAST_UNKNOWN) == unknown && bed.co2.state == 533);
  Group invalid;
  invalid.on_message(room);
  auto bad = room;
  for (auto value : {0, 0x7FFF, 0xFFFF}) {
    invalid.now += 60000;
    bad.payload[1] = value >> 8;
    bad.payload[2] = value;
    invalid.on_message(bad);
  }
  assert(invalid.number(Co2Number::INVALID_COUNT) == 3 &&
         invalid.number(Co2Number::INVALID_UNKNOWN_COUNT) == 1);
  assert(invalid.result(Co2Text::LAST_UNKNOWN).find("uptime_s=60") !=
         std::string::npos);
  invalid.now = 240000;
  invalid.on_message(room);
  assert(invalid.number(Co2Number::LAST_GAP) == 180);
  Group first_invalid;
  first_invalid.on_message(bad);
  assert(first_invalid.result(Co2Text::STATUS) == "invalid_value" &&
         first_invalid.number(Co2Number::INVALID_UNKNOWN_COUNT) == 0);
  assert(std::isnan(first_invalid.number(Co2Number::LAST_VALID)) &&
         std::isnan(first_invalid.number(Co2Number::LAST_GAP)));
  auto malformed = room;
  malformed.len = malformed.n_payload = 2;
  invalid.on_message(malformed);
  assert(invalid.co2.state == 533 &&
         invalid.result(Co2Text::LAST_RESULT) == "unsupported_length");
  malformed = room;
  malformed.payload[0] = 1;
  invalid.on_message(malformed);
  assert(invalid.co2.state == 533 &&
         invalid.result(Co2Text::LAST_RESULT) == "unsupported_index");
  auto directed =
      parse("092 I --- 37:021756 32:136559 --:------ 1298 003 000215");
  invalid.now += 1000;
  invalid.on_message(directed);
  assert(invalid.result(Co2Text::LAST_RESULT) == "valid");
  RamsesAddress::from_string("32:144941").to_bytes(directed.addr[1]);
  invalid.on_message(directed);
  assert(invalid.result(Co2Text::LAST_RESULT) == "wrong_destination" &&
         invalid.co2.state == 533);
  directed.type = RAMSES_MSG_W;
  invalid.on_message(directed);
  assert(invalid.result(Co2Text::LAST_RESULT) == "rejected_verb");
  Group duplicates;
  duplicates.on_message(room);
  duplicates.now = 499;
  auto copy = room;
  copy.rssi = 99;
  copy.addr[1][0] =
      42; // Unserialized absent slots are not part of a logical RF packet.
  copy.param[0] = 42;
  duplicates.on_message(copy);
  assert(duplicates.number(Co2Number::VALID_COUNT) == 1 &&
         duplicates.number(Co2Number::DUPLICATE_COUNT) == 1);
  assert(duplicates.number(Co2Number::LAST_VALID) == 0.499f);
  duplicates.now = 500;
  duplicates.on_message(room);
  assert(duplicates.number(Co2Number::VALID_COUNT) == 2);
  duplicates.now = 510;
  copy.payload[2]++;
  duplicates.on_message(copy);
  assert(duplicates.number(Co2Number::VALID_COUNT) == 3);
  Group wrap;
  wrap.now = UINT32_MAX - 100;
  wrap.on_message(room);
  wrap.now = 1000;
  wrap.on_message(room);
  assert(std::fabs(wrap.number(Co2Number::VALID_INTERVAL) - 1.101f) < 0.001f);
  // The longer stale threshold cannot lengthen a timeout gap for an identical
  // stream.
  for (auto stale : {600000u, 1800000u}) {
    Group g("37:021756", true, stale);
    g.on_message(room);
    g.now = 576000;
    g.on_message(room);
    g.now = 576000 + stale;
    g.loop();
    g.now = 2520000;
    g.on_message(room);
    assert(g.number(Co2Number::LAST_GAP) ==
           float(2520000 - 576000 - stale) / 1000);
  }
  // Publication policy is byte-for-byte identical with and without diagnostics.
  Group enabled, disabled("37:021756", false);
  std::vector<RamsesMessage> stream{room, copy,  bad,  malformed,
                                    room, other, probe};
  for (auto &msg : stream) {
    enabled.now += 60000;
    disabled.now = enabled.now;
    enabled.on_message(msg);
    disabled.on_message(msg);
    enabled.loop();
    disabled.loop();
  }
  assert(enabled.co2.history.size() == disabled.co2.history.size());
  for (size_t i = 0; i < enabled.co2.history.size(); ++i)
    assert(enabled.co2.history[i] == disabled.co2.history[i] ||
           (std::isnan(enabled.co2.history[i]) &&
            std::isnan(disabled.co2.history[i])));
  Group refreshed("37:021756", true, 1000);
  refreshed.on_message(room);
  refreshed.now = 499;
  refreshed.on_message(room);
  refreshed.now = 1000;
  refreshed.loop();
  assert(refreshed.co2.state == 533);
  refreshed.now = 1499;
  refreshed.loop();
  assert(std::isnan(refreshed.co2.state));
  assert(refreshed.number(Co2Number::VALID_COUNT) == 1 &&
         refreshed.number(Co2Number::DUPLICATE_COUNT) == 1);
  assert(refreshed.number(Co2Number::VALID_AGE) == 1);
  Group mixed;
  mixed.on_message(room);
  mixed.now = 1800000;
  mixed.loop();
  auto first_cause = mixed.result(Co2Text::LAST_UNKNOWN);
  mixed.now = 1860000;
  mixed.on_message(bad);
  assert(mixed.result(Co2Text::STATUS) == "invalid_value" &&
         mixed.result(Co2Text::LAST_UNKNOWN) == first_cause);
  mixed.now = 1920000;
  mixed.loop();
  assert(mixed.number(Co2Number::VALID_AGE) == 1920);
  assert(mixed.number(Co2Number::STALE_COUNT) == 1 &&
         mixed.number(Co2Number::INVALID_UNKNOWN_COUNT) == 0);
  mixed.on_message(other);
  assert(mixed.rx.state == 63 && mixed.number(Co2Number::LAST_RX) == 1860);
  mixed.now = 2520000;
  mixed.on_message(room);
  assert(mixed.number(Co2Number::LAST_GAP) == 720);
  bed.now = 2580000;
  bed.on_message(room);
  assert(bed.number(Co2Number::VALID_INTERVAL) == 60 &&
         bed.number(Co2Number::MAX_VALID_INTERVAL) == 2520);
  assert(bed.number(Co2Number::LAST_GAP) == 720 &&
         bed.result(Co2Text::LAST_UNKNOWN) == unknown);
  first_invalid.now = 1800000;
  first_invalid.loop();
  assert(first_invalid.result(Co2Text::STATUS) == "invalid_value" &&
         first_invalid.number(Co2Number::STALE_COUNT) == 0);
}

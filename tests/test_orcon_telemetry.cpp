#include "components/ramses_devices/ramses_telemetry.h"
#include <cassert>
#include <cmath>
using namespace esphome::ramses_devices;
using namespace esphome::ramses_esp;
RamsesMessage parse(const char *line) { RamsesMessage msg; assert(msg.from_hgi80(line)); return msg; }
class Telemetry : public RamsesTelemetry {
 public: uint32_t now{0};
 protected: uint32_t now_() const override { return now; }
};
int main() {
  auto room = parse("092  I --- 37:021756 --:------ 37:021756 1298 003 000215");
  auto values = decode_orcon(room);
  assert(values.values[size_t(OrconField::CO2)] == 533);
  assert(values.values[size_t(OrconField::RX_RAW)] == 92);
  auto raw = parse("063  I --- 37:021756 --:------ 37:021756 31E0 008 0000000001001E00");
  assert(decode_orcon(raw).values[size_t(OrconField::DEMAND_RAW)] == 30);
  auto hrc = parse("056  I --- 32:136559 --:------ 32:136559 31DA 030 00EF007FFF2E2606860942091405C36801000B1414003AEF00032202CF00");
  values = decode_orcon(hrc);
  auto check = [&](OrconField field, float value) { assert(std::fabs(values.values[size_t(field)] - value) < 0.06f); };
  check(OrconField::OUTDOOR_TEMPERATURE, 14.75); check(OrconField::SUPPLY_TEMPERATURE, 23.70);
  check(OrconField::EXTRACT_TEMPERATURE, 23.24); check(OrconField::EXHAUST_TEMPERATURE, 16.70);
  check(OrconField::SUPPLY_AIRFLOW, 28.9); check(OrconField::EXHAUST_AIRFLOW, 25.9);
  check(OrconField::TIMER_REMAINING, 58); assert(std::isnan(values.values[0]));
  auto rp = parse("102 RP --- 32:136559 29:205687 --:------ 31DA 030 00EF007FFF2E2406860938091505AD680100185A600000EF0012C2119100");
  values = decode_orcon(rp); check(OrconField::SUPPLY_AIRFLOW, 172.9); check(OrconField::EXHAUST_AIRFLOW, 161.9);
  Telemetry telemetry;
  esphome::sensor::Sensor co2, demand;
  telemetry.set_device_address("37:021756"); telemetry.set_unit("32:136559"); telemetry.set_stale_after(100);
  telemetry.set_field(size_t(OrconField::CO2), &co2); telemetry.set_field(size_t(OrconField::DEMAND_RAW), &demand);
  telemetry.on_message(room); assert(co2.state == 533);
  telemetry.now = 50; telemetry.on_message(room);
  telemetry.now = 100; telemetry.on_message(raw); telemetry.loop(); assert(co2.state == 533);
  telemetry.now = 151; telemetry.loop(); assert(std::isnan(co2.state)); assert(demand.state == 30);
  telemetry.on_message(room); assert(co2.state == 533);
  auto other = room; RamsesAddress::from_string("37:021761").to_bytes(other.addr[0]);
  telemetry.now = 200; telemetry.on_message(other); telemetry.now = 252; telemetry.loop(); assert(std::isnan(co2.state));
  auto probe = parse("065 RP --- 37:021761 18:000730 --:------ 1298 003 0001FA");
  telemetry.on_message(probe); assert(std::isnan(co2.state));
  Telemetry second_hub;
  esphome::sensor::Sensor isolated;
  second_hub.set_device_address("37:021756");
  second_hub.set_field(size_t(OrconField::CO2), &isolated);
  assert(!isolated.has_state()); // The first hub's callback never reaches this instance.
  auto reverse = room;
  RamsesAddress::from_string("32:136559").to_bytes(reverse.addr[0]);
  telemetry.on_message(reverse); assert(std::isnan(co2.state));
  auto missing = parse(" I --- 37:021756 --:------ 37:021756 1298 003 000215");
  assert(!decode_orcon(missing).present[size_t(OrconField::RX_RAW)]);
  hrc.payload[5] = 201; values = decode_orcon(hrc); assert(std::isnan(values.values[size_t(OrconField::EXTRACT_HUMIDITY)]));
  check(OrconField::SUPPLY_TEMPERATURE, 23.70);
}

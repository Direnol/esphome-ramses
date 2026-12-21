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
  Telemetry hrc_telemetry;
  esphome::binary_sensor::BinarySensor link;
  esphome::sensor::Sensor supply;
  hrc_telemetry.set_device_address("32:136559");
  hrc_telemetry.set_local_address("29:205687");
  hrc_telemetry.set_accept_rp(true);
  hrc_telemetry.set_link_timeout(500);
  hrc_telemetry.set_stale_after(100);
  hrc_telemetry.set_radio_link(&link);
  hrc_telemetry.set_field(size_t(OrconField::SUPPLY_TEMPERATURE), &supply);
  hrc_telemetry.setup();
  assert(link.has_state() && !link.state);
  hrc_telemetry.on_message(hrc);
  assert(link.state);
  hrc_telemetry.now = 101;
  hrc_telemetry.loop();
  assert(std::isnan(supply.state) &&
         link.state); // Numeric freshness is independent.
  hrc_telemetry.now = 499;
  hrc_telemetry.on_message(room);
  hrc_telemetry.now = 500;
  hrc_telemetry.loop();
  assert(!link.state);
  auto bad_status = rp;
  bad_status.payload[0] = 1;
  hrc_telemetry.on_message(bad_status);
  assert(!link.state);
  bad_status = rp;
  RamsesAddress::from_string("18:000730").to_bytes(bad_status.addr[1]);
  hrc_telemetry.on_message(bad_status);
  assert(!link.state);
  hrc_telemetry.on_message(rp);
  assert(link.state && !std::isnan(supply.state));
  auto short_status =
      parse("056  I --- 32:136559 --:------ 32:136559 31D9 003 000002");
  hrc_telemetry.now = 900;
  hrc_telemetry.on_message(short_status);
  hrc_telemetry.now = 1000;
  hrc_telemetry.loop();
  assert(link.state);
  hrc_telemetry.now = 1400;
  hrc_telemetry.loop();
  assert(!link.state);
  auto long_status = parse("056  I --- 32:136559 --:------ 32:136559 31D9 017 "
                           "0000020000000000000000000000000000");
  hrc_telemetry.on_message(long_status);
  assert(link.state);
  // Unsigned subtraction keeps liveness expiry correct across millis() wrap.
  hrc_telemetry.now = UINT32_MAX - 100;
  hrc_telemetry.on_message(rp);
  hrc_telemetry.now = 398;
  hrc_telemetry.loop();
  assert(link.state);
  hrc_telemetry.now = 399;
  hrc_telemetry.loop();
  assert(!link.state);
  auto bedroom601 =
      parse("060  I --- 37:021756 --:------ 37:021756 1298 003 000259");
  assert(decode_orcon(bedroom601).values[size_t(OrconField::CO2)] == 601);
  Telemetry bedroom_ttl;
  esphome::sensor::Sensor bedroom_value;
  bedroom_ttl.set_device_address("37:021756");
  bedroom_ttl.set_stale_after(600000);
  bedroom_ttl.set_field(size_t(OrconField::CO2), &bedroom_value);
  bedroom_ttl.on_message(bedroom601);
  bedroom_ttl.now = 599999;
  bedroom_ttl.loop();
  assert(bedroom_value.state == 601);
  bedroom_ttl.now = 600000;
  bedroom_ttl.loop();
  assert(std::isnan(bedroom_value.state));
  bedroom_ttl.on_message(bedroom601);
  assert(bedroom_value.state == 601);
  Telemetry hrc_ttl;
  esphome::sensor::Sensor hrc_value;
  hrc_ttl.set_device_address("32:136559");
  hrc_ttl.set_stale_after(300000);
  hrc_ttl.set_field(size_t(OrconField::SUPPLY_TEMPERATURE), &hrc_value);
  hrc_ttl.on_message(hrc);
  hrc_ttl.now = 299999;
  hrc_ttl.loop();
  assert(!std::isnan(hrc_value.state));
  hrc_ttl.now = 300000;
  hrc_ttl.loop();
  assert(std::isnan(hrc_value.state));
  hrc_ttl.on_message(hrc);
  assert(!std::isnan(hrc_value.state));

  Telemetry all_hrc;
  all_hrc.set_device_address("32:136559");
  std::array<esphome::sensor::Sensor, 13> sensors;
  for (size_t i = 0; i < 13; ++i)
    all_hrc.set_field(i, &sensors[i]);
  auto original_hrc = hrc;
  original_hrc.payload[5] = 46;
  all_hrc.on_message(original_hrc);
  const float expected_values[] = {NAN, 46, 38, 16.70, 23.70,  23.24, 14.75,
                                   0,   10, 10, 58,    28.872, 25.884};
  // Every configured HRC field is published through the real component
  // callback.
  for (size_t i = 0; i < 13; ++i) {
    if (std::isnan(expected_values[i]))
      assert(std::isnan(sensors[i].state));
    else
      assert(std::fabs(sensors[i].state - expected_values[i]) < 0.001f);
  }
  auto foreign_destination = hrc;
  foreign_destination.fields &= ~RAMSES_F_ADDR2;
  foreign_destination.fields |= RAMSES_F_ADDR1;
  RamsesAddress::from_string("32:144941").to_bytes(foreign_destination.addr[1]);
  foreign_destination.payload[9] = 0;
  all_hrc.on_message(foreign_destination);
  assert(std::fabs(sensors[size_t(OrconField::SUPPLY_TEMPERATURE)].state -
                   23.70) < 0.001f);
  Telemetry living;
  esphome::sensor::Sensor living_co2;
  living.set_device_address("37:021761"); living.set_unit("32:136559");
  living.set_stale_after(600000); living.set_field(size_t(OrconField::CO2), &living_co2);
  living.on_message(parse("065  I --- 37:021761 --:------ 37:021761 1298 003 00026A"));
  assert(living_co2.state==618);
  living.on_message(parse("065 RP --- 37:021761 18:000730 --:------ 1298 003 0001FA"));
  assert(living_co2.state==618);
  living.now=599999;
  living.on_message(parse("065  I --- 37:021761 32:144941 --:------ 1298 003 000259"));
  living.now=600000; living.loop(); assert(std::isnan(living_co2.state));
  living.on_message(parse("065  I --- 37:021761 32:136559 --:------ 1298 003 00026A"));
  assert(living_co2.state==618);

}

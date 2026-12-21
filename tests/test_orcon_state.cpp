#include "components/ramses_devices/orcon_state.h"
#include <cassert>
using namespace esphome::ramses_devices;
using namespace esphome::ramses_esp;
RamsesMessage parse(const char *text) {
  RamsesMessage msg;
  assert(msg.from_hgi80(text));
  return msg;
}
int main() {
  OrconState state;
  state.unit = RamsesAddress::from_string("32:136559");
  state.remote = RamsesAddress::from_string("29:205687");
  state.known = {RamsesAddress::from_string("37:021756"),
                 RamsesAddress::from_string("37:021761")};
  std::vector<RamsesMessage> sent;
  bool available = true;
  state.send = [&](const RamsesMessage &msg) {
    if (!available)
      return false;
    sent.push_back(msg);
    return true;
  };
  auto room = parse("065  I --- 37:021761 --:------ 37:021761 1298 003 00026A");
  assert(state.receive(room, 0).empty());
  assert(state.last_passive_rx.find("618") != std::string::npos);
  state.scope("known", 0);
  auto data = state.receive(room, 1);
  assert(data["co2_ppm"] == "618" && data["destination_id"].empty());
  auto repeat = room;
  repeat.rssi = 99;
  assert(state.receive(repeat, 200).empty());
  assert(!state.receive(room, 501).empty());
  auto neighbor = parse(
      "074  I --- 37:022289 32:144941 --:------ 31E0 008 0000000001001E00");
  assert(state.receive(neighbor, 502).empty());
  state.scope("related", 503);
  assert(state.receive(neighbor, 504).empty());
  auto unknown = neighbor;
  state.unit.to_bytes(unknown.addr[1]);
  assert(!state.receive(unknown, 505).empty());
  state.scope("all", 1000);
  assert(!state.receive(neighbor, 1001).empty());
  state.scope("all", 500000);
  state.tick(600001);
  assert(state.rx_scope == "all");
  state.tick(1100000);
  assert(state.rx_scope == "off");
  state.scope("all", 1100001);
  state.scope("known", 1100002);
  state.tick(1800000);
  assert(state.rx_scope == "known");
  assert(OrconState{}.rx_scope == "off");
  auto timer =
      parse("049  I --- 37:021756 --:------ 37:021756 22F3 007 00520D02040404");
  state.scope("off", 1800000);
  state.receive(timer, 1800001);
  assert(state.last_passive_command.find("780 min") != std::string::npos);
  assert(sent.empty());
  for (int mode = 1; mode <= 4; ++mode) {
    assert(state.command(mode, false, 2000000 + mode));
    auto expected = parse((" I --- 29:205687 32:136559 --:------ 22F1 003 000" +
                           std::to_string(mode) + "04")
                              .c_str());
    assert(sent.back().to_raw_frame() == expected.to_raw_frame());
  }
  auto status =
      parse("055  I --- 32:136559 --:------ 32:136559 31DA 030 "
            "00EF007FFF2E2406860942091305CC6801000C4242030BEF000D710C0800");
  assert(state.command(2, true, 2100000));
  auto expected =
      parse(" I --- 29:205687 32:136559 --:------ 22F3 007 00520D02040404");
  assert(sent.back().to_raw_frame() == expected.to_raw_frame());
  auto bad = status;
  RamsesAddress::from_string("32:136560").to_bytes(bad.addr[0]);
  state.receive(bad, 2100001);
  assert(state.last_command.find("queued") != std::string::npos);
  state.receive(status, 2100002);
  assert(state.actual.minutes == 779 &&
         state.last_command.find("confirmed") != std::string::npos);
  auto short_status = parse("091  I 133 32:136559 --:------ 32:136559 31D9 017 "
                            "000A030020202020202020202020202008");
  state.receive(short_status, 2100003);
  assert(state.actual.timer && state.actual.minutes == 779);
  assert(state.command(3, false, 2200000));
  state.tick(2220000);
  assert(state.last_command.find("timeout") != std::string::npos &&
         state.actual.minutes == 779);
  available = false;
  state.command(1, false, 2300000);
  assert(state.last_command.find("error") != std::string::npos);
  available = true;
  state.command(1, false, 2400000);
  state.command(3, false, 2400001);
  status.payload[18] = 1;
  state.receive(status, 2400002);
  assert(state.last_command.find("queued") != std::string::npos);
  status.payload[18] = 3;
  state.receive(status, 2400003);
  assert(state.last_command.find("confirmed") != std::string::npos &&
         !state.actual.timer);
  auto echo = sent.back();
  auto last = state.last_passive_command;
  state.receive(echo, 2400004);
  assert(state.last_passive_command == last);
  assert(state.actual.mode == 3);
  // Queue success and stale receive buffers are never execution confirmation.
  state.command(3, false, 2500000);
  status.received_at_ms = 2499999;
  state.receive(status, 2500001);
  assert(state.last_command.find("queued") != std::string::npos);
  status.received_at_ms = 2500002;
  state.receive(status, 2500003);
  assert(state.last_command.find("confirmed") != std::string::npos);
  const char *timer_payload[] = {"00520C00040404", "00123C01040404",
                                 "00520D02040404", "00123C03040404"};
  for (int mode = 0; mode < 4; ++mode) {
    state.command(mode, true, 2600000 + mode);
    assert(orcon_hex(sent.back().payload, sent.back().len) ==
           timer_payload[mode]);
  }
  state.self_commands = true;
  state.command(1, false, 2700000);
  auto self_expected =
      parse(" I --- 29:205687 --:------ 29:205687 22F1 003 000104");
  assert(sent.back().to_raw_frame() == self_expected.to_raw_frame());
  auto before = sent.size();
  state.scope("all", 2800000);
  for (int i = 0; i < 15; ++i) {
    auto frame = room;
    frame.payload[2] = i;
    auto result = state.receive(frame, 2800000 + i);
    assert((i < 10) == !result.empty());
  }
  assert(sent.size() ==
         before); // No scope change, journal update or RX can transmit.
  auto saved_command = state.last_command;
  auto saved_passive = state.last_passive_command;
  state.receive(room, 2802000);
  assert(state.last_command == saved_command &&
         state.last_passive_command == saved_passive);
  assert(state.last_passive_rx.size() < 255);
  state.scope("all", UINT32_MAX - 100);
  state.tick(599898);
  assert(state.rx_scope == "all");
  state.tick(599899);
  assert(state.rx_scope == "off");

  auto probe_reply =
      parse("065 RP --- 37:021761 18:000730 --:------ 1298 003 0001FA");
  auto panel = RamsesAddress::from_string("37:021761");
  auto hgi = RamsesAddress::from_string("18:000730");
  assert(orcon_probe_reply(probe_reply, panel, hgi, "1298", 100, 101));
  assert(
      !orcon_probe_reply(probe_reply, panel, state.remote, "1298", 100, 101));
  assert(!orcon_probe_reply(probe_reply, state.unit, hgi, "1298", 100, 101));
  assert(!orcon_probe_reply(probe_reply, panel, hgi, "12A0", 100, 101));
  assert(!orcon_probe_reply(probe_reply, panel, hgi, "1298", 100, 6100));
  auto co2_before = state.last_passive_rx;
  state.receive(probe_reply, 2803000);
  assert(state.last_passive_rx == co2_before);
  OrconState initial;
  initial.unit = state.unit;
  initial.remote = state.remote;
  auto startup = status;
  startup.received_at_ms = 0;
  startup.payload[18] = 0x41;
  initial.receive(startup, 1);
  assert(initial.actual.mode == -1);
  initial.receive(short_status, 2);
  assert(initial.actual.mode == 2);
  assert(initial.last_passive_rx.find("mode=2") != std::string::npos);
  assert(orcon_mode_name(4) == "auto");
  startup.payload[18] = 0x18;
  initial.scope("known", 10);
  auto automatic_event = initial.receive(startup, 11);
  assert(automatic_event.at("mode") == "auto");
  assert(initial.last_passive_rx.find("mode=auto") != std::string::npos);
  initial.command(4, false, 12);
  assert(initial.last_command.find("auto") != std::string::npos);
}

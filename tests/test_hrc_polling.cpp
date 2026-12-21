#include "components/ramses_esp/ramses_poller.h"
#include <cassert>
#include <vector>
using namespace esphome::ramses_esp;
static RamsesMessage parse(const char *line) {
  RamsesMessage msg;
  assert(msg.from_hgi80(line));
  return msg;
}
int main() {
  auto unit = RamsesAddress::from_string("32:136559");
  auto source = RamsesAddress::from_string("29:205687");
  RamsesPoller poller;
  poller.set_enabled(true);
  std::vector<RamsesMessage> sent;
  bool queue_ok = true;
  auto send = [&](const RamsesMessage &msg) {
    if (!queue_ok)
      return false;
    sent.push_back(msg);
    return true;
  };
  assert(poller.tick(100000, send) == 0); // Nothing opts in by default.
  poller.register_device(unit, PollerDeviceType::FAN);
  assert(!poller.get_tasks().empty());
  assert(poller.register_hrc_poll(unit, source, 60000, 10000, 10000, 0));
  assert(poller.get_tasks().empty());
  assert(poller.register_hrc_poll(unit, source, 60000, 10000, 10000, 5000));
  assert(!poller.register_hrc_poll(unit, source, 30000, 10000, 10000, 0));
  poller.register_device(unit, PollerDeviceType::FAN);
  assert(poller.get_tasks().empty()); // Later fan registration cannot
                                      // reintroduce legacy queries.
  assert(poller.tick(9999, send) == 0);
  assert(poller.tick(10000, send) == 1 && sent.size() == 1);
  auto expected = parse("RQ --- 29:205687 32:136559 --:------ 31DA 001 00");
  assert(sent[0].to_raw_frame() == expected.to_raw_frame());
  auto task = poller.get_hrc_poll(unit);
  assert(task->waiting && task->result == HrcPollResult::WAITING);
  auto reply =
      parse("102 RP --- 32:136559 29:205687 --:------ 31DA 030 "
            "00EF007FFF2E2406860938091505AD680100185A600000EF0012C2119100");
  auto wrong = reply;
  RamsesAddress::from_string("32:136560").to_bytes(wrong.addr[0]);
  poller.on_message(wrong, 11000);
  assert(task->waiting);
  wrong = reply;
  RamsesAddress::from_string("18:000730").to_bytes(wrong.addr[1]);
  poller.on_message(wrong, 11001);
  assert(task->waiting);
  wrong = reply;
  wrong.n_payload = 28;
  poller.on_message(wrong, 11002);
  assert(task->waiting);
  auto info =
      parse("056  I --- 32:136559 --:------ 32:136559 31DA 030 "
            "00EF007FFF2E2606860942091405C36801000B1414003AEF00032202CF00");
  poller.on_message(info, 11003);
  assert(task->waiting && task->saw_i);
  poller.on_message(reply, 11004);
  assert(!task->waiting && task->result == HrcPollResult::REPLY);
  assert(poller.tick(69999, send) == 0);
  assert(poller.tick(70000, send) == 1);
  poller.on_message(info, 71000);
  poller.tick(80000, send);
  assert(!task->waiting && task->result == HrcPollResult::ONLY_I);
  assert(poller.tick(130000, send) == 1);
  poller.on_message(reply, 140000); // A reply at the deadline is late.
  assert(!task->waiting && task->result == HrcPollResult::TIMEOUT);
  poller.set_tcp_client_connected(true);
  assert(poller.tick(300000, send) == 0);
  assert(task->paused);
  poller.set_tcp_client_connected(false);
  assert(poller.tick(300000, send, true) == 0); // Binding has priority.
  queue_ok = false;
  assert(poller.tick(300000, send) == 0);
  assert(task->result == HrcPollResult::QUEUE_UNAVAILABLE && !task->waiting);
  queue_ok = true;
  assert(poller.tick(300001, send) ==
         0); // No hot retry when queue is unavailable.
  assert(poller.tick(360000, send) == 1);
  poller.set_tcp_client_connected(true);
  poller.tick(370000, send);
  assert(task->result == HrcPollResult::TIMEOUT);
  poller.set_tcp_client_connected(false);
  assert(poller.tick(1000000, send) ==
         1); // One request after a long pause, never catch up.
  assert(poller.tick(1000500, send) == 0);
  RamsesPoller second_hub;
  second_hub.set_enabled(true);
  assert(second_hub.tick(1000000, send) == 0 && !second_hub.get_hrc_poll(unit));
  // Scheduler uses the hub's monotonic 64-bit time, including across uint32
  // wrap.
  RamsesPoller wrap;
  wrap.set_enabled(true);
  uint64_t start = uint64_t(UINT32_MAX) - 5000;
  assert(wrap.register_hrc_poll(unit, source, 60000, 10000, 10000, start));
  assert(wrap.tick(start + 9999, send) == 0);
  assert(wrap.tick(start + 10000, send) == 1);
  wrap.on_message(reply, start + 11000);
  assert(wrap.get_hrc_poll(unit)->result == HrcPollResult::REPLY);
}

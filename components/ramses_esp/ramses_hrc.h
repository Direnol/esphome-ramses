#pragma once

#include "ramses_message.h"

namespace esphome::ramses_esp {

// Installation-specific HRC status shapes. Field sentinels do not invalidate
// the whole report: an otherwise valid report still establishes radio contact.
inline bool is_hrc_status(const RamsesMessage &msg) {
  if (msg.n_payload != msg.len)
    return false;
  uint16_t code = (uint16_t(msg.opcode[0]) << 8) | msg.opcode[1];
  return (code == 0x31DA && msg.payload[0] == 0 &&
          (msg.len == 29 || msg.len == 30)) ||
         (code == 0x31D9 && (msg.len == 3 || msg.len == 17) &&
          msg.payload[0] == 0 && msg.payload[2] <= 7);
}

inline bool hrc_status_matches(const RamsesMessage &msg,
                               const RamsesAddress &unit,
                               const RamsesAddress &local) {
  if (!is_hrc_status(msg) || RamsesAddress::from_bytes(msg.addr[0]) != unit)
    return false;
  uint8_t flags =
      msg.fields & (RAMSES_F_ADDR0 | RAMSES_F_ADDR1 | RAMSES_F_ADDR2);
  if (msg.type == RAMSES_MSG_I)
    return flags == (RAMSES_F_ADDR0 | RAMSES_F_ADDR2) &&
           RamsesAddress::from_bytes(msg.addr[2]) == unit;
  return msg.type == RAMSES_MSG_RP && msg.opcode[1] == 0xDA && local.is_valid &&
         flags == (RAMSES_F_ADDR0 | RAMSES_F_ADDR1) &&
         RamsesAddress::from_bytes(msg.addr[1]) == local;
}

} // namespace esphome::ramses_esp

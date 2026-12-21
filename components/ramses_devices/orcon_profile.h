#pragma once

#include "components/ramses_esp/ramses_decoder.h"

namespace esphome::ramses_devices {

inline ramses_esp::RamsesMessage orcon_offer(
    const ramses_esp::RamsesAddress &remote, bool broadcast) {
  using namespace ramses_esp;
  auto offer = BindingPayload::encode_offer(remote, HvacScheme::ORCON);
  if (broadcast) {
    offer.fields &= ~RAMSES_F_ADDR2;
    offer.fields |= RAMSES_F_ADDR1;
    RamsesAddress::from_string("63:262142").to_bytes(offer.addr[1]);
  }
  return offer;
}

inline bool orcon_accept(const ramses_esp::RamsesMessage &msg,
                         const ramses_esp::RamsesAddress &remote,
                         const ramses_esp::RamsesAddress &device) {
  using namespace ramses_esp;
  if (!device.is_valid || msg.type != RAMSES_MSG_W ||
      msg.opcode[0] != 0x1F || msg.opcode[1] != 0xC9 ||
      (msg.fields & (RAMSES_F_ADDR0 | RAMSES_F_ADDR1 | RAMSES_F_ADDR2)) !=
          (RAMSES_F_ADDR0 | RAMSES_F_ADDR1) ||
      RamsesAddress::from_bytes(msg.addr[0]) != device ||
      RamsesAddress::from_bytes(msg.addr[1]) != remote ||
      msg.len != 12 || msg.n_payload != 12)
    return false;
  for (size_t i = 0; i < 12; i += 6) {
    if (msg.payload[i] != 0 || msg.payload[i + 1] != 0x31 ||
        msg.payload[i + 2] != (i == 0 ? 0xD9 : 0xDA) ||
        RamsesAddress::from_bytes(msg.payload + i + 3) != device)
      return false;
  }
  return true;
}

inline ramses_esp::RamsesMessage orcon_identity(
    const ramses_esp::RamsesAddress &remote,
    const ramses_esp::RamsesAddress &device) {
  return ramses_esp::RamsesMessageBuilder::info().from(remote).to(device)
      .opcode(0x10E0).payload({0x00,0x00,0x01,0xC8,0x27,0x0A,0x01,0x67,
          0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x11,0x0B,0x07,0xE5,
          0x56,0x4D,0x4E,0x2D,0x31,0x35,0x4C,0x46,0x30,0x31,
          0,0,0,0,0,0,0,0,0,0});
}

inline ramses_esp::RamsesMessage orcon_command(
    const ramses_esp::RamsesAddress &remote,
    const ramses_esp::RamsesAddress &device,
    ramses_esp::FanPresetMode mode, bool self) {
  using namespace ramses_esp;
  uint8_t speed = mode == FanPresetMode::LOW ? 1 :
                  mode == FanPresetMode::MEDIUM ? 2 :
                  mode == FanPresetMode::HIGH ? 3 : 4;
  auto builder = RamsesMessageBuilder::info().from(remote);
  if (self)
    builder.addr2(remote);
  else
    builder.to(device);
  return builder.opcode(0x22F1).payload({0, speed, 4});
}
} // namespace esphome::ramses_devices

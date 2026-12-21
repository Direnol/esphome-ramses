import re

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import button, fan
from esphome.const import CONF_ID

AUTO_LOAD = ["ramses_devices", "button"]
DEPENDENCIES = ["ramses_esp"]

CONF_SCHEME = "scheme"
CONF_FAKE_REMOTE_ADDRESS = "fake_remote_address"
CONF_REMOTE_ADDRESS = "remote_address"
CONF_PAIRING_BUTTON = "pairing_button"
CONF_PAIRING_TIMEOUT = "pairing_timeout"

from .. import (
    CONF_DEVICE_ADDRESS,
    CONF_RAMSES_ADDRESS,
    CONF_RAMSES_ESP_ID,
    RamsesESPComponent,
    ramses_devices_ns,
    ramses_esp_ns,
)

RamsesFan = ramses_devices_ns.class_("RamsesFan", fan.Fan, cg.Component)
RamsesFanPairingButton = ramses_devices_ns.class_(
    "RamsesFanPairingButton", button.Button, cg.Component
)
HvacScheme = ramses_esp_ns.enum("HvacScheme", is_class=True)

HVAC_SCHEMES = {
    "orcon": HvacScheme.ORCON,
    "vasco": HvacScheme.VASCO,
    "itho": HvacScheme.ITHO,
    "zehnder": HvacScheme.ZEHNDER,
    "hopper": HvacScheme.HOPPER,
    "generic": HvacScheme.HOPPER,
}


def validate_address(value):
    value = cv.string(value)
    if not re.fullmatch(r"[0-9]{2}:[0-9]{6}", value):
        raise cv.Invalid("Expected a RAMSES address TT:IIIIII")
    kind, number = map(int, value.split(":"))
    if kind > 63 or number > 262143 or value == "63:262142":
        raise cv.Invalid("Expected a unicast RAMSES address")
    return value


def validate_orcon(config):
    options = ("pairing_offer", "profile", "command_addressing")
    if any(key in config for key in options) and config[CONF_SCHEME] != "orcon":
        raise cv.Invalid("Orcon options require scheme: orcon")
    if config[CONF_SCHEME] == "orcon":
        for key in (CONF_DEVICE_ADDRESS, CONF_RAMSES_ADDRESS,
                    CONF_FAKE_REMOTE_ADDRESS, CONF_REMOTE_ADDRESS):
            if key in config:
                validate_address(config[key])
    if any(key in config for key in options):
        device = config.get(CONF_DEVICE_ADDRESS) or config.get(CONF_RAMSES_ADDRESS)
        remote = config.get(CONF_FAKE_REMOTE_ADDRESS) or config.get(CONF_REMOTE_ADDRESS)
        if not device or not remote or device == remote:
            raise cv.Invalid("Orcon options require separate device_address and remote_address")
    return config


CONFIG_SCHEMA = cv.All(
    fan.fan_schema(RamsesFan)
    .extend(
        {
            cv.GenerateID(CONF_RAMSES_ESP_ID): cv.use_id(RamsesESPComponent),
            cv.Optional(CONF_DEVICE_ADDRESS): cv.string,
            cv.Optional(CONF_RAMSES_ADDRESS): cv.string,
            cv.Optional(CONF_FAKE_REMOTE_ADDRESS): cv.string,
            cv.Optional(CONF_REMOTE_ADDRESS): cv.string,
            cv.Optional(CONF_SCHEME, default="orcon"): cv.enum(
                HVAC_SCHEMES, lower=True
            ),
            cv.Optional("pairing_offer"): cv.one_of("broadcast", "self", lower=True),
            cv.Optional("profile"): cv.one_of("vmn_15lf01", "none", lower=True),
            cv.Optional("command_addressing"): cv.one_of("direct", "self", lower=True),
            cv.Optional(CONF_PAIRING_BUTTON): button.button_schema(
                RamsesFanPairingButton,
            ),
            cv.Optional(
                CONF_PAIRING_TIMEOUT, default="30s"
            ): cv.positive_time_period_milliseconds,
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
    validate_orcon,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await fan.register_fan(var, config)

    parent = await cg.get_variable(config[CONF_RAMSES_ESP_ID])
    cg.add(var.set_parent(parent))

    addr = config.get(CONF_DEVICE_ADDRESS) or config.get(CONF_RAMSES_ADDRESS)
    if addr is not None:
        cg.add(var.set_device_address(addr))

    remote_addr = config.get(CONF_FAKE_REMOTE_ADDRESS) or config.get(
        CONF_REMOTE_ADDRESS
    )
    if remote_addr is not None:
        cg.add(var.set_fake_remote_address(remote_addr))

    if CONF_SCHEME in config:
        cg.add(var.set_scheme(config[CONF_SCHEME]))

    if "pairing_offer" in config:
        cg.add(var.set_pairing_offer_broadcast(config["pairing_offer"] == "broadcast"))
    if "profile" in config:
        cg.add(var.set_profile_vmn_15lf01(config["profile"] == "vmn_15lf01"))
    if "command_addressing" in config:
        cg.add(var.set_command_self(config["command_addressing"] == "self"))

    if CONF_PAIRING_BUTTON in config:
        timeout_ms = config[CONF_PAIRING_TIMEOUT]
        btn = await button.new_button(config[CONF_PAIRING_BUTTON])
        await cg.register_component(btn, config[CONF_PAIRING_BUTTON])
        cg.add(btn.set_fan(var))
        cg.add(btn.set_timeout_ms(timeout_ms))

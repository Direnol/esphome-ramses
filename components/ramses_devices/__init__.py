import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components import button, select, text_sensor
from esphome.const import CONF_ID
from esphome.core import CORE

CODEOWNERS = ["@wlcrs"]
DEPENDENCIES = ["ramses_esp"]

ramses_devices_ns = cg.esphome_ns.namespace("ramses_devices")
ramses_esp_ns = cg.esphome_ns.namespace("ramses_esp")

RamsesESPComponent = ramses_esp_ns.class_("RamsesESPComponent", cg.Component)

CONF_RAMSES_ESP_ID = "ramses_esp_id"
CONF_DEVICE_ADDRESS = "device_address"
CONF_CONTROLLER_ADDRESS = "controller_address"
CONF_RAMSES_ADDRESS = "ramses_address"
CONF_ZONE_INDEX = "zone_index"
CONF_RELAY_INDEX = "relay_index"

OrconPanel = ramses_devices_ns.class_("OrconPanel", cg.Component)
OrconPanelSelect = ramses_devices_ns.class_("OrconPanelSelect", select.Select)
OrconPanelButton = ramses_devices_ns.class_("OrconPanelButton", button.Button)


def address(value):
    import re

    value = cv.string(value)
    if not re.fullmatch(r"[0-9]{2}:[0-9]{6}", value):
        raise cv.Invalid("Expected TT:NNNNNN")
    kind, number = map(int, value.split(":"))
    if kind >= 63 or number > 262143 or value == "00:000000":
        raise cv.Invalid("Expected a unicast RAMSES address")
    return value


def validate_panel(config):
    if (
        not config["device_address"].startswith("32:")
        or config["remote_address"] == config["device_address"]
    ):
        raise cv.Invalid("Orcon panel requires a class 32 unit and a separate remote")
    if "diagnostics" in config:
        cv.requires_component("api")(config)
    return config


PANEL_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(OrconPanel),
            cv.Required("ramses_esp_id"): cv.use_id(RamsesESPComponent),
            cv.Required("device_address"): address,
            cv.Required("remote_address"): address,
            cv.Optional("command_addressing", default="direct"): cv.one_of(
                "direct", "self"
            ),
            cv.Optional("known_sources", default=[]): cv.ensure_list(address),
            cv.Optional("mode"): select.select_schema(OrconPanelSelect),
            cv.Optional("timer_1"): button.button_schema(OrconPanelButton),
            cv.Optional("timer_2"): button.button_schema(OrconPanelButton),
            cv.Optional("timer_3"): button.button_schema(OrconPanelButton),
            cv.Optional("timer_0"): button.button_schema(OrconPanelButton).extend(
                {cv.Optional("disabled_by_default", default=True): cv.boolean}
            ),
            cv.Optional("last_command"): text_sensor.text_sensor_schema(
                entity_category="diagnostic"
            ),
            cv.Optional("last_passive_command"): text_sensor.text_sensor_schema(
                entity_category="diagnostic"
            ),
            cv.Optional("last_passive_rx"): text_sensor.text_sensor_schema(
                entity_category="diagnostic"
            ),
            cv.Optional("probes"): cv.ensure_list(
                cv.Schema(
                    {
                        cv.Required("target"): address,
                        cv.Required("source"): address,
                        cv.Required("button"): button.button_schema(
                            OrconPanelButton, entity_category="diagnostic"
                        ),
                        cv.Required("result"): text_sensor.text_sensor_schema(
                            entity_category="diagnostic"
                        ),
                    }
                )
            ),
            cv.Optional("diagnostics"): cv.Schema(
                {
                    cv.Required("rx_scope"): select.select_schema(
                        OrconPanelSelect, entity_category="diagnostic"
                    ),
                    cv.Optional("rx_10min"): button.button_schema(
                        OrconPanelButton, entity_category="diagnostic"
                    ),
                }
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    validate_panel,
)

CONFIG_SCHEMA = cv.Schema({cv.Optional("orcon"): cv.ensure_list(PANEL_SCHEMA)})


def AUTO_LOAD(config):
    return ["button", "select", "text_sensor"] if config and config.get("orcon") else []


async def to_code(config):
    for item in config.get("orcon", []):
        cg.add_define("USE_RAMSES_ORCON_PANEL")
        var = cg.new_Pvariable(item[CONF_ID])
        await cg.register_component(var, item)
        parent = await cg.get_variable(item["ramses_esp_id"])
        cg.add(var.set_parent(parent))
        cg.add(var.set_device_address(item["device_address"]))
        cg.add(var.set_remote(item["remote_address"]))
        cg.add(var.set_self_commands(item["command_addressing"] == "self"))
        known = set(item["known_sources"])
        for entry in CORE.config.get("sensor", []):
            if (
                str(entry.get("ramses_esp_id")) == str(item["ramses_esp_id"])
                and "device_address" in entry
            ):
                known.add(entry["device_address"])
        for source in sorted(known):
            cg.add(var.add_known(source))
        if "mode" in item:
            entity = await select.new_select(
                item["mode"], options=["1", "2", "3", "Auto", "0 (status only)"]
            )
            cg.add(entity.set_panel(var, False))
            cg.add(var.set_mode(entity))
        for mode in range(4):
            key = f"timer_{mode}"
            if key in item:
                entity = await button.new_button(item[key])
                cg.add(entity.set_panel(var, mode))
        for index, key in enumerate(
            ("last_command", "last_passive_command", "last_passive_rx")
        ):
            if key in item:
                entity = await text_sensor.new_text_sensor(item[key])
                cg.add(var.set_journal(index, entity))
        for index, probe in enumerate(item.get("probes", [])):
            result = await text_sensor.new_text_sensor(probe["result"])
            cg.add(var.add_probe(probe["target"], probe["source"], result))
            entity = await button.new_button(probe["button"])
            cg.add(entity.set_panel(var, 100 + index))
        if "diagnostics" in item:
            cg.add_define("USE_RAMSES_ORCON_EVENTS")
            cg.add_define("USE_API_HOMEASSISTANT_SERVICES")
            diagnostic = item["diagnostics"]
            entity = await select.new_select(
                diagnostic["rx_scope"], options=["off", "known", "related", "all"]
            )
            cg.add(entity.set_panel(var, True))
            cg.add(var.set_scope_select(entity))
            if "rx_10min" in diagnostic:
                entity = await button.new_button(diagnostic["rx_10min"])
                cg.add(entity.set_panel(var, 10))


RamsesEntityBase = ramses_devices_ns.class_("RamsesEntityBase")


def final_validate(config):
    seen = set()
    diagnostic_hubs = set()
    probe_hubs = set()
    full = fv.full_config.get()
    for item in config.get("orcon", []):
        key = (str(item["ramses_esp_id"]), item["device_address"])
        if key in seen:
            raise cv.Invalid("Only one Orcon panel may own a hub/unit")
        seen.add(key)
        for option, owners in (
            ("diagnostics", diagnostic_hubs),
            ("probes", probe_hubs),
        ):
            if option in item:
                if key[0] in owners:
                    raise cv.Invalid(
                        f"Only one {option} owner per radio hub is allowed"
                    )
                owners.add(key[0])
        for entry in full.get("fan", []):
            if (str(entry.get("ramses_esp_id")), entry.get("device_address")) == key:
                raise cv.Invalid(
                    "Use the Orcon select/buttons or the legacy fan for this unit, not both"
                )
        for entry in full.get("sensor", []):
            same = (str(entry.get("ramses_esp_id")), entry.get("device_address")) == key
            if (
                same
                and "poll" in entry
                and entry["poll"]["source"] != item["remote_address"]
            ):
                raise cv.Invalid(
                    "Orcon controls and telemetry poll must share the configured local ID"
                )
    return config


FINAL_VALIDATE_SCHEMA = final_validate

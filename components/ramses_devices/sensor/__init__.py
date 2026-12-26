import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components import binary_sensor, sensor, text_sensor

from .. import (
    CONF_DEVICE_ADDRESS,
    CONF_RAMSES_ESP_ID,
    RamsesEntityBase,
    RamsesESPComponent,
    ramses_devices_ns,
)


def AUTO_LOAD(config):
    components = ["ramses_esp", "ramses_devices"]
    if config and "radio_link" in config:
        components.append("binary_sensor")
    if config and ("poll_status" in config or "co2_diagnostics" in config):
        components.append("text_sensor")
    return components


DEPENDENCIES = ["ramses_esp"]

RamsesSensor = ramses_devices_ns.class_(
    "RamsesSensor", sensor.Sensor, cg.Component, RamsesEntityBase
)
RamsesSensorType = ramses_devices_ns.enum("RamsesSensorType")

CONF_ZONE_INDEX = "zone_index"
CONF_RELAY_INDEX = "relay_index"
CONF_TYPE = "type"

SENSOR_TYPES = {
    "zone_temperature": RamsesSensorType.ZONE_TEMPERATURE,
    "zone_setpoint": RamsesSensorType.ZONE_SETPOINT,
    "outdoor_temperature": RamsesSensorType.OUTDOOR_TEMPERATURE,
    "heat_demand": RamsesSensorType.HEAT_DEMAND,
    "relay_demand": RamsesSensorType.RELAY_DEMAND,
    "co2": RamsesSensorType.CO2,
    "indoor_humidity": RamsesSensorType.INDOOR_HUMIDITY,
    "outdoor_humidity": RamsesSensorType.OUTDOOR_HUMIDITY,
    "air_quality_temperature": RamsesSensorType.AIR_QUALITY_TEMPERATURE,
    "bypass_position": RamsesSensorType.BYPASS_POSITION,
    "filter_remaining_days": RamsesSensorType.FILTER_REMAINING_DAYS,
    "filter_lifetime_days": RamsesSensorType.FILTER_LIFETIME_DAYS,
    "filter_remaining_percent": RamsesSensorType.FILTER_REMAINING_PERCENT,
    "opentherm_modulation": RamsesSensorType.OPENTHERM_MODULATION,
    "flow_temperature": RamsesSensorType.OPENTHERM_FLOW_TEMP,
    "return_temperature": RamsesSensorType.OPENTHERM_RETURN_TEMP,
    "battery_level": RamsesSensorType.BATTERY_LEVEL,
    "supply_temperature": RamsesSensorType.SUPPLY_TEMPERATURE,
    "exhaust_temperature": RamsesSensorType.EXHAUST_TEMPERATURE,
    "supply_fan_speed": RamsesSensorType.SUPPLY_FAN_SPEED,
    "exhaust_fan_speed": RamsesSensorType.EXHAUST_FAN_SPEED,
    "remaining_mins": RamsesSensorType.REMAINING_MINS,
    "actuator_modulation": RamsesSensorType.ACTUATOR_MODULATION,
    "ufh_min_temp": RamsesSensorType.UFH_MIN_TEMP,
    "ufh_max_temp": RamsesSensorType.UFH_MAX_TEMP,
    "spider_temperature": RamsesSensorType.SPIDER_TEMPERATURE,
    "fault_code": RamsesSensorType.FAULT_CODE,
}

LEGACY_SCHEMA = (
    sensor.sensor_schema(
        RamsesSensor,
        accuracy_decimals=0,
    )
    .extend(
        {
            cv.GenerateID(CONF_RAMSES_ESP_ID): cv.use_id(cg.Component),
            cv.Required(CONF_TYPE): cv.enum(SENSOR_TYPES, lower=True),
            cv.Optional(CONF_DEVICE_ADDRESS): cv.string,
            cv.Optional(CONF_ZONE_INDEX): cv.int_range(min=0, max=255),
            cv.Optional(CONF_RELAY_INDEX): cv.int_range(min=0, max=255),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def legacy_to_code(config):
    var = cg.new_Pvariable(config[cv.CONF_ID])
    await cg.register_component(var, config)
    await sensor.register_sensor(var, config)

    hub = await cg.get_variable(config[CONF_RAMSES_ESP_ID])
    cg.add(var.set_parent(hub))
    cg.add(var.set_sensor_type(config[CONF_TYPE]))

    if CONF_DEVICE_ADDRESS in config:
        cg.add(var.set_device_address(config[CONF_DEVICE_ADDRESS]))
    if CONF_ZONE_INDEX in config:
        cg.add(var.set_zone_index(config[CONF_ZONE_INDEX]))
    if CONF_RELAY_INDEX in config:
        cg.add(var.set_relay_index(config[CONF_RELAY_INDEX]))


RamsesTelemetry = ramses_devices_ns.class_(
    "RamsesTelemetry", cg.Component, RamsesEntityBase
)
# Order matches OrconField. Units are intentionally absent for uncalibrated raw values.
TELEMETRY_FIELDS = {
    "co2": ("ppm", 0, "carbon_dioxide"),
    "extract_humidity": ("%", 0, "humidity"),
    "outdoor_humidity": ("%", 0, "humidity"),
    "exhaust_temperature": ("°C", 2, "temperature"),
    "supply_temperature": ("°C", 2, "temperature"),
    "extract_temperature": ("°C", 2, "temperature"),
    "outdoor_temperature": ("°C", 2, "temperature"),
    "bypass_position": ("%", 1, None),
    "exhaust_fan_speed": ("%", 1, None),
    "supply_fan_speed": ("%", 1, None),
    "timer_remaining": ("min", 0, "duration"),
    "supply_airflow": ("m³/h", 1, "volume_flow_rate"),
    "exhaust_airflow": ("m³/h", 1, "volume_flow_rate"),
    "demand_raw": (None, 0, None),
    "rx_raw": (None, 0, None),
    "last_button_code": (None, 0, None),
    "humidity": ("%", 0, "humidity"),
}


def physical_address(value):
    import re

    value = cv.string(value)
    if not re.fullmatch(r"[0-9]{2}:[0-9]{6}", value):
        raise cv.Invalid("Expected TT:NNNNNN")
    kind, number = map(int, value.split(":"))
    if kind > 63 or number > 262143 or kind == 63 or value == "00:000000":
        raise cv.Invalid("Expected a physical unicast RAMSES address")
    return value


def bounded_duration(value):
    value = cv.positive_time_period_milliseconds(value)
    if not 1 <= value.total_milliseconds <= 2147483647:
        raise cv.Invalid("Duration must be between 1ms and 2147483647ms")
    return value


POLL_SCHEMA = cv.Schema(
    {
        cv.Required("source"): physical_address,
        cv.Optional("interval", default="60s"): bounded_duration,
        cv.Optional("timeout", default="10s"): bounded_duration,
        cv.Optional("startup_delay", default="10s"): bounded_duration,
    }
)


CO2_NUMBERS = {
    "last_rx": "s",
    "last_valid": "s",
    "valid_age": "s",
    "rx_interval": "s",
    "valid_interval": "s",
    "max_valid_interval": "s",
    "valid_count": None,
    "invalid_count": None,
    "rejected_count": None,
    "duplicate_count": None,
    "stale_count": None,
    "invalid_unknown_count": None,
    "last_gap": "s",
}
CO2_TEXTS = ("raw", "last_result", "status", "last_unknown")
CO2_SCHEMA = cv.Schema(
    {
        cv.Optional("debug", default=False): cv.boolean,
        **{
            cv.Optional(key): sensor.sensor_schema(
                accuracy_decimals=3 if unit else 0,
                entity_category="diagnostic",
                **({"unit_of_measurement": unit} if unit else {}),
            )
            for key, unit in CO2_NUMBERS.items()
        },
        **{
            cv.Optional(key): text_sensor.text_sensor_schema(
                entity_category="diagnostic"
            )
            for key in CO2_TEXTS
        },
    }
)


GROUP_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(RamsesTelemetry),
        cv.Required(CONF_RAMSES_ESP_ID): cv.use_id(RamsesESPComponent),
        cv.Required(CONF_DEVICE_ADDRESS): physical_address,
        cv.Optional("co2_diagnostics"): CO2_SCHEMA,
        cv.Optional("unit"): physical_address,
        cv.Optional("local_address"): physical_address,
        cv.Optional("accept_rp", default=False): cv.boolean,
        cv.Optional("passive_only"): cv.boolean,
        cv.Optional("poll"): POLL_SCHEMA,
        cv.Optional("radio_link"): binary_sensor.binary_sensor_schema(
            device_class="connectivity", entity_category="diagnostic"
        ),
        cv.Optional("link_timeout", default="5min"): bounded_duration,
        cv.Optional("poll_status"): text_sensor.text_sensor_schema(
            entity_category="diagnostic"
        ),
        cv.Optional("stale_after", default="10min"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(max=cv.TimePeriod(milliseconds=2147483647)),
        ),
        **{
            cv.Optional(key): sensor.sensor_schema(
                accuracy_decimals=accuracy,
                state_class="measurement",
                **({"unit_of_measurement": unit} if unit else {}),
                **({"device_class": device_class} if device_class else {}),
            )
            for key, (unit, accuracy, device_class) in TELEMETRY_FIELDS.items()
        },
    }
).extend(cv.COMPONENT_SCHEMA)


def validate_group(config):
    explicit_accept_rp = config.get("accept_rp")
    config = GROUP_SCHEMA(config)
    config.setdefault("passive_only", "poll" not in config)
    if "co2_diagnostics" in config and "co2" not in config:
        raise cv.Invalid(
            "co2_diagnostics requires the existing co2 sensor in the same group"
        )
    if not config["passive_only"] and "poll" not in config:
        raise cv.Invalid("passive_only: false requires an explicit poll block")
    if "poll" in config:
        if config["passive_only"]:
            raise cv.Invalid("passive_only cannot be combined with poll")
        poll = config["poll"]
        if poll["interval"].total_milliseconds < 1000:
            raise cv.Invalid("poll.interval must be at least 1s")
        if poll["timeout"] > poll["interval"]:
            raise cv.Invalid("poll.timeout must not exceed poll.interval")
        if poll["source"] == config[CONF_DEVICE_ADDRESS]:
            raise cv.Invalid("poll.source must be a separate local address")
        if "local_address" in config and config["local_address"] != poll["source"]:
            raise cv.Invalid("local_address must match poll.source")
        if explicit_accept_rp is False:
            raise cv.Invalid("poll requires accept_rp: true")
        config["local_address"] = poll["source"]
        config["accept_rp"] = True
    if ("poll" in config or "radio_link" in config) and not config[
        CONF_DEVICE_ADDRESS
    ].startswith("32:"):
        raise cv.Invalid("HRC poll and radio_link require a class 32 unit")
    if "poll_status" in config and "poll" not in config:
        raise cv.Invalid("poll_status requires poll")
    if config["accept_rp"] and "local_address" not in config:
        raise cv.Invalid("accept_rp requires local_address")
    return config


def config_schema(config):
    return LEGACY_SCHEMA(config) if CONF_TYPE in config else validate_group(config)


CONFIG_SCHEMA = config_schema


def final_validate(config):
    if CONF_TYPE in config:
        return config
    key = (str(config[CONF_RAMSES_ESP_ID]), config[CONF_DEVICE_ADDRESS])
    groups = [
        entry
        for entry in fv.full_config.get().get("sensor", [])
        if entry.get("platform") == "ramses_devices"
        and CONF_TYPE not in entry
        and (str(entry.get(CONF_RAMSES_ESP_ID)), entry.get(CONF_DEVICE_ADDRESS)) == key
    ]
    active = [entry for entry in groups if "poll" in entry]
    if active:
        if any(entry["passive_only"] for entry in groups):
            raise cv.Invalid(
                "The same hub/device cannot be passive_only and actively polled"
            )
        if any(entry["poll"] != active[0]["poll"] for entry in active):
            raise cv.Invalid("Conflicting poll settings for the same hub/device")
    if "co2_diagnostics" in config and sum("co2" in group for group in groups) != 1:
        raise cv.Invalid("co2_diagnostics requires one CO2 publisher per hub/source")
    return config


FINAL_VALIDATE_SCHEMA = final_validate


async def to_code(config):
    if CONF_TYPE in config:
        return await legacy_to_code(config)
    var = cg.new_Pvariable(config[cv.CONF_ID])
    await cg.register_component(var, config)
    hub = await cg.get_variable(config[CONF_RAMSES_ESP_ID])
    cg.add(var.set_parent(hub))
    cg.add(var.set_device_address(config[CONF_DEVICE_ADDRESS]))
    cg.add(var.set_stale_after(config["stale_after"].total_milliseconds))
    cg.add(var.set_passive_only(config["passive_only"]))
    if "co2_diagnostics" in config:
        cg.add(var.enable_co2_diagnostics())
        cg.add(var.set_co2_debug(config["co2_diagnostics"]["debug"]))
        cg.add(var.set_diagnostic_hub(str(config[CONF_RAMSES_ESP_ID])))
        diagnostic = config["co2_diagnostics"]
        for index, key in enumerate(CO2_NUMBERS):
            if key in diagnostic:
                entity = await sensor.new_sensor(diagnostic[key])
                cg.add(var.set_co2_number(index, entity))
        for index, key in enumerate(CO2_TEXTS):
            if key in diagnostic:
                entity = await text_sensor.new_text_sensor(diagnostic[key])
                cg.add(var.set_co2_text(index, entity))
    cg.add(var.set_accept_rp(config["accept_rp"]))
    cg.add(var.set_link_timeout(config["link_timeout"].total_milliseconds))
    if "poll" in config:
        poll = config["poll"]
        cg.add(
            var.set_poll(
                poll["interval"].total_milliseconds,
                poll["timeout"].total_milliseconds,
                poll["startup_delay"].total_milliseconds,
            )
        )
    if "radio_link" in config:
        entity = await binary_sensor.new_binary_sensor(config["radio_link"])
        cg.add(var.set_radio_link(entity))
    if "poll_status" in config:
        entity = await text_sensor.new_text_sensor(config["poll_status"])
        cg.add(var.set_poll_status(entity))
    if "unit" in config:
        cg.add(var.set_unit(config["unit"]))
    if "local_address" in config:
        cg.add(var.set_local_address(config["local_address"]))
    for index, key in enumerate(TELEMETRY_FIELDS):
        if key in config:
            entity = await sensor.new_sensor(config[key])
            cg.add(var.set_field(index, entity))

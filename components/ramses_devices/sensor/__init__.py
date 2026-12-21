import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor

from .. import (
    CONF_DEVICE_ADDRESS,
    CONF_RAMSES_ESP_ID,
    RamsesEntityBase,
    ramses_devices_ns,
)

AUTO_LOAD = ["ramses_esp", "ramses_devices"]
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


RamsesTelemetry = ramses_devices_ns.class_("RamsesTelemetry", cg.Component, RamsesEntityBase)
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


GROUP_SCHEMA = cv.Schema({
    cv.GenerateID(): cv.declare_id(RamsesTelemetry),
    cv.Required(CONF_RAMSES_ESP_ID): cv.use_id(cg.Component),
    cv.Required(CONF_DEVICE_ADDRESS): physical_address,
    cv.Optional("unit"): physical_address,
    cv.Optional("local_address"): physical_address,
    cv.Optional("accept_rp", default=False): cv.boolean,
    cv.Optional("passive_only", default=True): cv.boolean,
    cv.Optional("stale_after", default="10min"): cv.All(
        cv.positive_time_period_milliseconds, cv.Range(max=cv.TimePeriod(milliseconds=2147483647))),
    **{cv.Optional(key): sensor.sensor_schema(
        accuracy_decimals=accuracy, state_class="measurement",
        **({"unit_of_measurement": unit} if unit else {}),
        **({"device_class": device_class} if device_class else {}))
       for key, (unit, accuracy, device_class) in TELEMETRY_FIELDS.items()},
}).extend(cv.COMPONENT_SCHEMA)


def validate_group(config):
    config = GROUP_SCHEMA(config)
    if not config["passive_only"]:
        raise cv.Invalid("Grouped telemetry currently supports passive_only: true")
    if config["accept_rp"] and "local_address" not in config:
        raise cv.Invalid("accept_rp requires local_address")
    return config


def config_schema(config):
    return LEGACY_SCHEMA(config) if CONF_TYPE in config else validate_group(config)


CONFIG_SCHEMA = config_schema


async def to_code(config):
    if CONF_TYPE in config:
        return await legacy_to_code(config)
    var = cg.new_Pvariable(config[cv.CONF_ID])
    await cg.register_component(var, config)
    hub = await cg.get_variable(config[CONF_RAMSES_ESP_ID])
    cg.add(var.set_parent(hub))
    cg.add(var.set_device_address(config[CONF_DEVICE_ADDRESS]))
    cg.add(var.set_stale_after(config["stale_after"].total_milliseconds))
    cg.add(var.set_accept_rp(config["accept_rp"]))
    if "unit" in config:
        cg.add(var.set_unit(config["unit"]))
    if "local_address" in config:
        cg.add(var.set_local_address(config["local_address"]))
    for index, key in enumerate(TELEMETRY_FIELDS):
        if key in config:
            entity = await sensor.new_sensor(config[key])
            cg.add(var.set_field(index, entity))

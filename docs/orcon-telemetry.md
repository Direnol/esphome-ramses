# Passive Orcon telemetry

The grouped sensor interface is an opt-in installation profile alongside the
existing `type:` sensor syntax. It uses the decoded `RamsesMessage` callbacks
already dispatched from the radio receive queue in the main loop. It never
registers a device with the active poller and does not send commands. Existing
fan pairing, commands, radio calibration and generic vendor decoders are intact.

The starting revision for this work was
`93e90df4224d3e87228b6dabe8097cf9214c6e76` on `work/orcon-radio`.

[The passive example](../examples/orcon-passive.yaml) contains all 13 HRC numeric
fields and both room panels, with local components, DevKit V1 ESP-IDF, UART1,
SCK18/MOSI23/MISO19/CS25, GDO0 TX27/GDO2 RX26, +62000 Hz and 4 MHz SPI.
Those IDs and the frequency correction belong to one installation only.
This example builds without the native API and without new transmit activity.

To add a CO2 panel, add a group under `sensor`:

```yaml
- platform: ramses_devices
  ramses_esp_id: radio
  device_address: "37:021762"  # Replace with the panel's own ID
  unit: "32:136559"
  passive_only: true
  stale_after: 10min
  co2:
    name: "Orcon Additional Room CO2"
```

A group is local to its `ramses_esp_id`. All its fields must originate from the
configured `device_address`. Self I frames must have SRC/absent/SRC addresses;
direct I frames must target `unit` if it is configured. RP is excluded unless
`accept_rp: true` and a matching `local_address` are both configured. The HRC
example enables RP reception to the virtual remote; panels use only unsolicited I.
Unknown but valid panel IDs do not require pairing.

Each configured field has its own freshness timestamp. A repeated valid value
refreshes it, other fields and codes do not. Expiration publishes NaN once;
a new valid measurement restores it. Invalid recognized fields publish NaN
without discarding neighboring fields. RX Raw is the original gateway header
number, has no dBm unit, and is absent when the receive metadata is unavailable.

Optional fields are `co2`, `extract_humidity`, `outdoor_humidity`,
`exhaust_temperature`, `supply_temperature`, `extract_temperature`,
`outdoor_temperature`, `bypass_position`, `exhaust_fan_speed`, `supply_fan_speed`,
`timer_remaining`, `supply_airflow`, `exhaust_airflow`, `demand_raw`, `rx_raw`,
`last_button_code`, and `humidity`. Airflow is raw times 0.036 m³/h, not percent.
`demand_raw` is byte 6 of the known 31E0 variant and has no inferred units.

Button codes 1/2/3/4 mean low/medium/high/Auto. Codes 5/6/7/8 mean the observed
timer profiles 1 for 60 minutes, 2 for 13 hours, 3 for 60 minutes, and 0 for
12 hours. Identical Auto packets cannot distinguish the two panel colors.
Humidity accepts the known 12A0 length 3 or 7 variant; not every panel emits it.

Use a single owner of the SPI bus and one `ramses_esp` hub. Remove the old
lambda/string parser and its sensor publishers when switching to grouped fields.
Do not enable both publishers for the same HA entity. Do not retain an external
polling package alongside a future native poll configuration.

## Implementation boundary

This commit implements passive numeric telemetry only. It does not yet implement
explicit HRC polling, command confirmations, mode/select synchronization, Radio
Link and text diagnostics, sequential panel probes, or the optional Home Assistant
event stream. `passive_only: false` is rejected rather than silently pretending to
poll. The complete task 2 acceptance criteria are therefore not yet met.

Local validation uses ESPHome 2026.12.2, ESP-IDF 6.1.1 and the existing CMake suite
plus OrconTelemetryTest. No board, RF transmission, upload or push is involved.

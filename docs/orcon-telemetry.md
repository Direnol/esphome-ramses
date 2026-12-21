# Orcon telemetry and HRC polling

For the optional confirmed controls, passive journals and HA RX events, see the
[current Orcon audit and complete configuration](orcon-audit.md).

The grouped sensor interface is an opt-in installation profile alongside the
existing `type:` sensor syntax. It uses the decoded `RamsesMessage` callbacks
already dispatched from the radio receive queue in the main loop. Without an
explicit `poll` block it never registers a device with the active poller and does
not send requests. Existing fan commands, radio calibration and generic vendor
decoders are intact.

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
polling package alongside the native poll configuration.

## Periodic HRC polling and Radio Link

The polling follow-up starts from `8c460faec9c17c778d82786106dab412920c1417`.
Use [the full polling example](../examples/orcon-polling.yaml) for all HRC fields
and both passive panels. For native Home Assistant entities, use
[the API variant](../examples/orcon-polling-api.yaml), replace its Wi-Fi
placeholders, and add the ESPHome device to Home Assistant. Under its diagnostic
entities, enable/display **Orcon Radio Link** and **Orcon Last Poll** if hidden.
No Home Assistant event permissions or user lambdas are needed for these entities.

Add these options to the HRC sensor group, alongside its numeric fields:

```yaml
sensor:
  - platform: ramses_devices
    ramses_esp_id: radio
    device_address: "32:136559"
    poll:
      source: "29:205687"
      startup_delay: 10s
      interval: 60s
      timeout: 10s
    link_timeout: 5min
    radio_link:
      name: "Orcon Radio Link"
    poll_status:
      name: "Orcon Last Poll"
    stale_after: 5min
    supply_temperature:
      name: "Orcon Supply Temperature"
```

This produces exactly one periodic request schedule for the configured hub/unit,
regardless of the number of fields:

```text
RQ --- 29:205687 32:136559 --:------ 31DA 001 00
```

`poll.source` is the separately reserved local remote address. Polling does not
start pairing. An unbound or unreachable installation may ignore requests; queue
acceptance is not confirmation of delivery. Use the already paired remote ID from
your configuration, never clone a physical panel. The IDs above describe one
installation and are not defaults. An HGI source such as `18:000730` is also
accepted, but the installation's willingness to answer it must be verified.

| Setting | Default | Meaning |
| --- | --- | --- |
| `poll` | absent | No new TX unless explicitly configured |
| `poll.source` | required | Local source and expected RP destination |
| `poll.startup_delay` | 10s | Delay from group setup to the first request |
| `poll.interval` | 60s | Request period, measured from the last queue attempt |
| `poll.timeout` | 10s | Deadline for a matching RP, measured from queue acceptance |
| `link_timeout` | 5min | Time since the last valid HRC status before link OFF |
| `stale_after` | 10min | Per-field freshness, independent of Radio Link |

For example, set `poll.interval: 30s` and `link_timeout: 2min` to request twice
per minute and report disconnection after two minutes without valid status.
These are firmware YAML settings; changing them requires rebuilding and updating
the configuration. `poll.timeout` must not exceed the interval. Durations must
be positive and at most 2147483647 ms; the request interval must be at least 1s.
A lost request does not trigger a fast retry. The next attempt waits the regular
interval, including when the TX queue is unavailable.

`poll` automatically enables matching RP reception and uses `poll.source` as
`local_address`. Explicitly conflicting `local_address`, `accept_rp: false`, or
`passive_only: true` are rejected. Only class 32 units support this poll profile.
Repeated groups for the same hub/unit may repeat identical poll settings; the
scheduler deduplicates them. Conflicting settings or a passive-only group for
that same hub/unit are rejected. Room panels remain passive and are never polled
because an individual value has become stale.

The native poller owns this address's schedule, replacing legacy automatic
FAN/device polls for that address even if the fan registers later. Other units
and vendor schedules retain their existing behavior. Do not retain external
lambda, interval or TCP polling of the same unit. Polling pauses while a TCP
client is connected, the radio is paused by the multiplexer, or a configured fan
is pairing. After a long pause, only the next request is due, not a backlog.
Existing queued transmissions retain their normal ordering and CSMA handling.

**Orcon Radio Link** is a diagnostic binary sensor with connectivity device class.
It starts OFF, turns ON after a valid status from the selected HRC, and turns OFF
once `link_timeout` elapses without another valid status. It accepts standalone
I SRC/absent/SRC and, when RP reception is enabled, RP SRC/local/absent. Known
status shapes are 31DA length 29/30 with leading 00 and 31D9 length 3/17 with
leading 00 and a recognized mode byte. A short 31D9 establishes contact without
inventing timer duration. Wrong units, destinations, malformed status and room
sensor traffic do not refresh the link. A report with unavailable individual
fields still establishes contact; those fields remain unknown. A failed poll
alone does not immediately switch the link OFF, and OFF does not erase numeric
fields before their own `stale_after` expires. Link expiry is evaluated even
while active polling is paused.

**Orcon Last Poll** is an optional diagnostic text sensor (a result, not a wall
clock timestamp):

| State | Meaning |
| --- | --- |
| `idle` | Registered; first request is not yet due |
| `waiting` | Request accepted by the queue; awaiting matching RP |
| `received_rp` | Valid 31DA RP from the selected unit to `poll.source` before deadline |
| `received_only_i` | Valid self I 31DA arrived, but no matching RP before deadline |
| `timeout` | No matching 31DA response before deadline |
| `queue_unavailable` | Queue rejected the request; nothing was counted as a reply |

I reports update sensors and Radio Link but do not finish a pending query. A
31D9 also refreshes Radio Link but does not answer a 31DA query. Late RP may
still refresh telemetry and Radio Link; it does not retroactively complete an
expired poll. The scheduler uses the hub's monotonic 64-bit time; link and field
expiry use wrap-safe unsigned differences. No network clock is required.

To monitor the link passively, add just `radio_link` and `link_timeout` to the
passive HRC group in the passive example. Those options alone send no requests;
without spontaneous HRC status the link will stay OFF. Keep `local_address` and
`accept_rp: true` if replies to the selected local address should count too.

## Validation and remaining work

Native tests cover startup/period/deadline, exact request serialization, both
response addresses, malformed and late replies, self I without RP, queue failure,
TCP and binding pauses, resumption without catch-up, duplicate FAN registration,
isolated pollers and clock rollover. Telemetry tests cover independent field/link
expiry and recovery, valid 31D9/31DA, invalid frames and unrelated sources.
`python tests/test_hrc_config.py` validates public polling and link settings,
conflicting groups, legacy type sensors and passive compatibility through the
real ESPHome config loader. Run it in the environment containing ESPHome.

Command confirmations, mode/select synchronization, sequential panel probes and
the optional Home Assistant RX event stream are provided by the opt-in controller
described in [the subsequent audit](orcon-audit.md). No
board RF behavior is established by native tests or firmware compilation. On the
board, verify the first RQ, the configured interval, the matching RP and changed
sensor values; then verify link OFF after the configured silence period and ON
on recovery. Ensure only one polling owner is active before testing.

Validation of this polling follow-up (2026-12-21): 16/16 native CTest suites,
21/21 HRC configuration cases and 11/11 existing Orcon configuration cases
passed; Ruff check/format and `git diff --check` passed. ESPHome config and compile
passed for the previous `orcon-esp32.yaml`, passive `orcon-passive.yaml`, polling
without API (`orcon-polling.yaml`) and polling with native API/Wi-Fi
(`orcon-polling-api.yaml`). Environment: ESPHome 2026.12.2, ESP-IDF 6.1.1,
CMake 4.5.1 and AppleClang 21. Outputs are under `/tmp`; ESPHome also uses its
normal user cache. No push, upload, binding reset or real RF transmission was
performed.

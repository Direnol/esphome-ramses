# Orcon audit and Home Assistant controls

Audit base: `46d160c9184a10d380f4c0d9c6b3b2969e6f89fc`, branch
`work/orcon-radio`. The initial tree was clean. No AGENTS.md was found. Prior
commit messages and documentation were treated as claims, not test evidence.
The radio calibration, SPI driver, TCP configuration and binding protocol are
unchanged. No real RF, upload, reset, pairing or push is part of this audit.

## Ready configurations and migration

Use [esp32devk12.yaml](../examples/esp32devk12.yaml) for the complete installation.
It contains the 15 named sensors, additional room metrics, one HRC poll owner,
Radio Link, Mode select, timer buttons, three independent journals, RX Scope,
RX 10 min and explicit room probes. The local component path is relative to the
example file. The unit/remote/panel IDs and +62000 Hz adjustment describe this
installation only. The HGI probe variant is
[esp32devk12-hgi-probes.yaml](../examples/esp32devk12-hgi-probes.yaml).

Copy `secrets.yaml.example` to **examples/secrets.yaml** and fill in Wi-Fi
credentials; the main example uses `!secret wifi_ssid` / `!secret wifi_password`.
Do not commit the secrets file. The example uses DevKit V1 ESP-IDF, UART1,
SCK18/MOSI23/MISO19/CS25, GDO0 TX27/GDO2 RX26 and 4 MHz SPI.

Remove the old package's SPI/UART owner, string parser, lambda sensor publishers,
periodic/TCP polling and controls for this HRC. Keep one `ramses_esp`, the grouped
telemetry and one `ramses_devices.orcon` controller. Do not retain both a legacy
fan and this select/button controller for the same unit: validation rejects that
configuration. Existing fan-only configurations remain supported, including
binding. The new controller does not bind or copy a physical remote ID; it uses
the already configured virtual remote. Reuse its ID for the poll source.

The complete example starts RX events OFF and sends no control commands until a
user acts. Only the explicit existing HRC poll runs automatically (10 s startup,
60 s interval, 10 s reply deadline). Room panels remain passive. A manual probe
is a separate explicit request and pauses the periodic HRC poll while active.

## Verified receive and control paths

RX passes `RamsesFrameHandler::handle_rx_done` / `RamsesMessage::is_valid`, the
existing radio-task callback and `rx_msg_queue_`, then
`RamsesESPComponent::loop`. Only this main-loop drain invokes `on_message` and
raw message subscribers. `RamsesTelemetry::matches/handle_message` routes and
publishes numeric fields; `OrconPanel::handle_message` routes state, journals and
events. Neither subscriber runs in the radio task. The numeric field order is
shared between `OrconField`, Python `TELEMETRY_FIELDS` and `set_field` codegen;
native publication tests and the generated `configure_sensor` calls verify it.

Control passes root `PANEL_SCHEMA` / `to_code` entity registration,
`OrconPanelSelect::control` or `OrconPanelButton::press_action`,
`OrconPanel::command`, `OrconState::command`, `orcon_control_message` and the
existing `orcon_command` helper, then `RamsesESPComponent::send_message`, the
existing TX queue, `process_tx_queue`, `RamsesMessage::to_raw_frame` and
`RamsesFrameHandler::tx_write`. Confirmation takes the separate RX path back to
`OrconState::receive`, never the send return value. Firmware compilation verifies
the installed Select, Button, Sensor and native event APIs; it cannot establish
that RF reached the unit or that HA accepted an event.

## Controls and observed state

The primary interface is **Orcon Mode** plus timer buttons. Mode choices 1/2/3/Auto
produce exactly `000104/000204/000304/000404` in I 22F1. Mode 0 has a read-only
`0 (status only)` option, used to display an observed zero timer without
pretending permanent OFF. Selecting that display option sends nothing.

Timer buttons produce I 22F3:

| Button | Payload | Duration |
| --- | --- | --- |
| Orcon Speed 1 for 60 min | `00123C01040404` | 60 min |
| Orcon Speed 2 for 13 h | `00520D02040404` | 780 min |
| Orcon Speed 3 for 60 min | `00123C03040404` | 60 min |
| Orcon Zero for 12 h (experimental) | `00520C00040404` | 720 min |

The zero button is disabled by default in HA. It means a temporary observed mode
with both fans at zero, not a permanent OFF command. All virtual timer sends
still need verification against the actual installation. `command_addressing`
is `direct` or `self`, using the configured source ID and the existing queue.
One action queues one command, with no automatic retransmission.

The controller keeps actual state separate from desired state. Select state
changes only from matching HRC status. Long 31D9 b2=02/03/04/05 means
1/2/3/Auto; 01 means observed zero. 31DA b18=01/02/03 means 1/2/3,
18/58 means Auto, 0B/0C/0D means timers 1/2/3, and 15 means timer 0.
Hex 41 is unknown, never speed 1. Short status cannot establish timer duration
or cancel a known timer. Full non-timer status exits a temporary mode.

**Orcon Last Command** includes a monotonic counter, requested mode/duration and
`queued`, `confirmed`, `timeout` or `error`. A matching status within 20 s confirms
an observed state, not cryptographic or causal proof that our transmitter caused
it. Timers additionally need full status and a remainder within one minute of
the requested duration. RX metadata excludes frames physically received before
the command was queued, even if they are drained from the queue later. A quick
new command supersedes the pending confirmation; the latest journal is preserved.
Queue failure and timeout preserve the last real Mode state. RX, startup, API
reconnect and select publication do not call the send path.

The legacy fan was audited rather than given a new OFF meaning. It advertises
100 speed steps, quantizes 1..33 / 34..66 / 67..100 to three levels, optimistically
publishes before RF confirmation, rejects OFF in the VMN profile and uses a
generic 31D9 mapping. Auto also does not represent a fixed rotor percentage.
Its generic API therefore does not faithfully express this installation's
capabilities. Native fan tests exercise the boundaries and the unsupported OFF;
the new example deliberately uses the confirmed select/buttons instead. Rotor
percentages remain separate telemetry sensors. Other vendors retain their fan
behavior.

## Journals and passive telemetry

**Orcon Last Passive Command** records I 22F1/22F3 from a known self source or a
source addressed to this HRC: source, mode, timer, direct/self and a receipt
counter. It is an observed request, not execution confirmation. Local remote TX
and its echoes, RP and telemetry cannot overwrite it.

**Orcon Last Passive RX** records passive I measurements/status for known self
sources or directed to this HRC, with source, code, compact values/units and a
counter. A repeated value is still a new receipt. State is bounded below 255
bytes. All three journals continue while RX Scope is off; they need no wall clock.
RP probe replies never renew passive room CO2 or replace these I journals.

Room CO2 expires independently after 10 min and HRC fields after 5 min. Repeated
valid values refresh only their own field. 31E0, commands, diagnostics and other
IDs cannot keep CO2 alive. Missing HRC CO2 stays unknown; no room fallback exists.
Zero bypass, humidity, fan percentage, airflow and timer are valid. Invalid
individual values publish NaN without discarding neighbors. The example's room
humidity is optional because not all panels emit 12A0. `demand_raw` is raw 31E0
byte 6; `rx_raw` is a gateway header number, not a dBm measurement.

**Orcon Radio Link** is OFF until a valid self I 31D9/31DA from the selected HRC
or correctly addressed RP 31DA arrives. After 5 min without that evidence it
turns OFF. RP 31D9, neighbor frames, TX, Wi-Fi and HA connectivity do not refresh
it. Numeric freshness and link expiry are independent. **Orcon Last Poll** keeps
reply/only-I/queue/timeout states and now displays `paused` for TCP, binding or
radio pauses. The regular poll schedule is still one per unit, not per field.

## RX Scope and Home Assistant events

**Orcon RX Scope** is an HA select with off/known/related/all:

- off: disables diagnostic events only.
- known: sources configured for this hub (sensor groups, selected HRC and
  `known_sources`, including the bathroom remote in the example).
- related: known plus an unknown source explicitly addressed to this HRC.
  An unknown self source has no demonstrated installation association.
- all: all incoming valid frames, including unknown self and neighbors. It
  creates no device entities and makes no ownership claim.

**Orcon RX 10 min** starts/restarts all for ten minutes. Manual all has the same
limit. Choosing another scope cancels that deadline. Expiry publishes off;
reboot always starts off. No legacy diagnostic switch existed at the audit base,
so there is no second switch state to synchronize. There is at most one event
publisher and one manual-probe owner per hub.

Enable **Allow the device to perform Home Assistant actions** in the ESPHome
integration's device configuration. Open **Developer Tools → Events**, listen to
`esphome.ramses_rx`, and enable known or RX 10 min. No `homeassistant.event`
automation is needed in ESPHome: codegen enables the native action/event API.
Without diagnostics the controller compiles without HA API; see
[orcon-controls-minimal.yaml](../examples/orcon-controls-minimal.yaml).

Event data is a flat mapping of **strings**, following the installed native
`CustomAPIDevice::fire_homeassistant_event` interface. Example:

```json
{"gateway":"esp32devk12","source_id":"37:021761","destination_id":"","scope":"self","rx_scope":"known","verb":"I","code":"1298","payload":"00026A","co2_ppm":"618","rx_raw":"065"}
```

Frame `scope` is direct/self/broadcast; `rx_scope` is the diagnostic filter. Self
has an empty destination, never the configured HRC. Unknown codes retain raw
code/payload. Recognized metrics include CO2, humidity, temperatures, fan/bypass
percentages, airflow, mode, timer, demand and button code. Deduplication uses the
encoded header/sequence, addresses, opcode and payload, ignoring RSSI, with a
32-entry cache and 500 ms interval. Publishing is limited to 10 events/second.
Disconnected HA gets no deferred event queue; journals and sensors still run.
Event delivery and action permission must be verified with a real HA instance.

```yaml
triggers:
  - trigger: event
    event_type: esphome.ramses_rx
    event_data:
      source_id: "37:021761"
      code: "1298"
conditions:
  - condition: template
    value_template: "{{ trigger.event.data.co2_ppm | int(0) > 1000 }}"
actions:
  - action: persistent_notification.create
    data:
      message: "Living room CO2: {{ trigger.event.data.co2_ppm | int }} ppm"
```

## Manual probes

The optional `probes` list creates explicit buttons/results. The full example
uses the virtual remote; the HGI example uses 18:000730. A press sends RQ 10E0,
1298, 12A0 with payload 00, separated by six-second response windows. Another
probe press while active is ignored. Responses must match source, destination,
code and deadline; passive room sensors still ignore them. Results accumulate
RP/timeout per step and decoded CO2 when present. Queue error ends the sequence.
No buttons means no panel probe TX. The six-second scheduler and native API
adapter compile, but physical probe responses need board verification.

## Coverage matrix

Paths are relative to the repository. Shared sensor path S is
`orcon_telemetry.h:decode_orcon` → `ramses_telemetry.h:matches/handle_message`
→ `sensor/__init__.py:GROUP_SCHEMA/to_code` → ESPHome sensor publication,
under `components/ramses_devices/`. The matrix distinguishes native tests and
firmware/codegen validation from board/HA acceptance.

| Area / entity | Before | Fixed / path and symbol | Automated verification | Still on board / HA |
| --- | --- | --- | --- | --- |
| Orcon Bedroom CO2 | Implemented, not fully audited | S; source 37:021756, 601 ppm | OrconTelemetryTest, compiled unique sensor | Actual broadcasts, 10-min expiry |
| Orcon Living Room CO2 | Implemented | S; I-only 618 ppm, RP 506 ignored | State/telemetry tests, codegen | Actual broadcasts |
| Orcon Bypass Position | Implemented | S b17 /2, zero valid | All-HRC publication replay | Damper motion |
| Orcon Exhaust Airflow | Implemented | S u16(27) ×0.036 | 25.884 m³/h replay, metadata | Physical flow calibration |
| Orcon Exhaust Fan Speed | Implemented | S b19 /2 | 10% replay | Rotor reading |
| Orcon Exhaust Temperature | Implemented | S i16(7)/100 | 16.70 °C replay | Probe location |
| Orcon Extract Humidity | Implemented | S b5 | 46%, invalid isolated | Actual humidity |
| Orcon Extract Temperature | Implemented | S i16(11)/100 | 23.24 °C replay | Probe location |
| Orcon Outdoor Humidity | Implemented | S b6 | 38% replay | Actual humidity |
| Orcon Outdoor Temperature | Implemented | S i16(13)/100 | 14.75 °C replay | Probe location |
| Orcon Supply Airflow | Implemented | S u16(25) ×0.036 | 28.872 m³/h replay | Physical flow calibration |
| Orcon Supply Fan Speed | Implemented | S b20 /2 | 10% replay | Rotor reading |
| Orcon Supply Temperature | Implemented | S i16(9)/100 | 23.70 °C replay | Probe location |
| Orcon CO2 | Present but legitimately unknown | S u16(3), no fallback | NaN 7FFF alongside valid rooms | Whether this HRC supplies CO2 |
| Orcon Timer Remaining | Present | S u16(21), independent | 58/779 min, short status retention | Countdown/expiry |
| HRC routing/link | Accepted RP 31D9 and overly broad directed I path | `ramses_hrc.h:hrc_status_matches`, telemetry matches | Negative destination and native expiry | 5-min loss/recovery |
| Last Poll / pause | No visible pause | `ramses_poller.*:tick`, telemetry loop | HrcPollingTest, four firmware variants | Real RP timing/CSMA |
| Last Command | Absent | `orcon_state.h:command/receive/tick` | Exact payloads, stale RX, supersession, error/20s timeout | HRC reacts to virtual sends |
| Passive journals | Absent | `OrconState::receive` | Off independence, no TX, echo/RP exclusion | Real panel cadence |
| Mode and timers | Fan optimistic/generic; no confirmed select | `orcon_mode_state`, `OrconPanelSelect/Button` | Long 31D9, full 31DA, exact TX and native fan boundary audit | All timer types, especially zero |
| RX scopes/events | Absent | `OrconState::scope/receive`, `OrconPanel::handle_message`; root schema/codegen | Scope/neighbor/dedup/rate/restart/wrap tests; full native API compile | HA permissions and delivery |
| Manual probes | Absent at base | `OrconPanel::probe/loop`, `orcon_probe_reply` | RP matcher negative tests, schema/codegen/compile | Six-second sequence and real replies |
| Optionality / duplicates | No new controls to register | root `FINAL_VALIDATE_SCHEMA`, compile guards | All 15 generated objects unique, optional no-API compile, legacy config/compile | No old package remains active |

## Reproduction and HA acceptance

```sh
cmake -S tests -B /tmp/ramses-build
cmake --build /tmp/ramses-build -j4
ctest --test-dir /tmp/ramses-build --output-on-failure
python tests/test_orcon_audit_config.py /path/to/generated/src/main.cpp
python tests/test_hrc_config.py
python tests/test_orcon_config.py
esphome config examples/esp32devk12.yaml
esphome compile examples/esp32devk12.yaml
esphome compile examples/orcon-controls-minimal.yaml
esphome compile examples/orcon-esp32.yaml
git diff --check
```

For the codegen test, the optional main.cpp argument points to the generated
**compiled** full example, so the test inspects actual `configure_sensor` calls,
not comments or YAML names. Secret fixtures for local validation live only under
`/tmp`; production secrets were neither read nor committed. No historical patch
generators or user lambdas are used.

In HA, inspect Controls (Mode and timer buttons), Sensors (all 15, with HRC CO2
allowed unknown), and Diagnostic (Radio Link, poll and three journals). Check a
physical panel command appears in the passive journal and that subsequent HRC
status changes Mode. Try one ordinary speed and inspect queued → confirmed or
timeout; verify telemetry never sends commands. Test RX known/related/all and
permission-controlled events, repeat RX 10 min and manually return to off.
Verify journals/sensors keep updating while off. Finally verify 5/10-minute
expiry and recovery, request pause while TCP is connected, and one regular poll
owner. Virtual timers remain experimental until explicitly verified on this HRC.

Validation completed locally on 2026-12-21 with ESPHome 2026.12.2, ESP-IDF 6.1.1,
CMake 4.5.1 and AppleClang 21: 17/17 CTest suites passed, including the new
OrconStateTest; 21 polling and 11 legacy Orcon schema cases passed. The audit
schema test passed with all 15 compiled sensor registrations and metadata checks.
Full API, minimal controls without API and legacy fan firmware builds passed.
The HGI probe variant passed config validation. Ruff check/format, formatting of
new C++ files and `git diff --check` passed. Build outputs/logs and secret fixtures
were kept under `/tmp`; ESPHome also used its normal cache. These are software
checks, not a radio or Home Assistant delivery test.

The Python parity fixture harness and full corpus validation also passed:
10,989 full-corpus frames and 54 variants across 24 opcodes. The corresponding
native decoder fixture tests are included in the 17 CTest suites.

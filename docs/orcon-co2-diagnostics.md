# Investigating Orcon CO2 unknown gaps

The observation is not yet a diagnosis of a panel, the radio, ESPHome or Home
Assistant. RX Raw can update from 31E0, 22F1 and other codes without any 1298.
The observed roughly 4 min 48 s interval belongs to 31E0; the 1298 period remains
unknown. With the **same** valid measurement stream and only timeout loss,
raising `stale_after` cannot make an unknown gap longer. Measurements taken on
different nights are not the same input stream.

Audit base: `4a9e27abcabe64129e271a32ef9e9b63cccf7bdd`, clean branch
`work/orcon-radio`; no AGENTS.md was found. The audit confirmed two independent
ways to publish unknown: an accepted invalid ppm immediately, and expiration of
a previously valid field. Unsupported length/index is a third case: no CO2
publication occurs at all. The implementation preserves that policy.

## Examples and insertion into an existing installation

- [Full two-room configuration](../examples/orcon-co2-diagnostics.yaml): all
  diagnostic fields for Bedroom and Living Room, each with `stale_after: 30min`.
- [Compact two-room configuration](../examples/orcon-co2-diagnostics-compact.yaml):
  status, age, last unknown/gap, raw payload and last result.

Both use local components and `!secret wifi_ssid` / `!secret wifi_password` from
`examples/secrets.yaml`. Radio pins/calibration, the 60 s HRC 31DA poll, controls,
other numeric fields and RX Scope are retained. The new variants omit probes and
Orcon Last Passive RX; they are not required for this observation. Existing
examples remain compatible and unchanged. Addresses belong only to these examples
and test fixtures, not to defaults or decoder logic.

In an existing YAML, edit the **existing** Bedroom group under its current
`sensor:` list; do not add a second `sensor:` or duplicate CO2 publisher/ID.
Change its threshold and insert the nested block below. Repeat for Living Room,
using that group's existing address 37:021761 and unique Living Room names:

```yaml
    stale_after: 30min
    # Keep the existing co2 entity and its name unchanged.
    co2_diagnostics:
      status:
        name: "Orcon Bedroom CO2 Status"
      valid_age:
        name: "Orcon Bedroom CO2 Valid Age"
      last_unknown:
        name: "Orcon Bedroom CO2 Last Unknown"
      last_gap:
        name: "Orcon Bedroom CO2 Last Gap"
      last_result:
        name: "Orcon Bedroom CO2 Last Result"
      raw:
        name: "Orcon Bedroom CO2 Raw"
```

Keep `passive_only: true`, `unit: "32:136559"` and the existing CO2 names.
Add one standard ESPHome `platform: uptime` sensor to the existing list **only
if none already exists**. The ready examples have exactly one Orcon Uptime.
Optionally add `rx_queue_overflows: {name: "Orcon RX Queue Overflows"}` inside
the existing `ramses_esp:` block. None of these options sends an RF request.
Do not add fallback panel polling, hold the old CO2 value, or auto-adjust its TTL.

Every metric is optional, including text-only subsets. A block requires the
existing `co2` sensor in that group. Validation prevents two grouped CO2
publishers for a diagnosed hub/source. Without the block the entity set and
publication policy remain unchanged. No API, clocks, RX Scope, HA events, TCP,
user lambdas or external automations are needed by the diagnostic engine.
For overnight HA history the normal ESPHome API connection and Recorder must
of course be working; ensure the new diagnostic entities are included in Recorder.

## Metrics and their clocks

All new entities are diagnostic. Everything is RAM-only and resets on reboot;
no flash writes or restoration of old counters are performed. Numeric states
are ESPHome floats; time metrics use three decimal places so sub-second RF copies
remain visible, while counters use zero decimal places. Durations/times have unit `s`, not a wall-clock timestamp
or timestamp device class. `last_rx` and `last_valid` are **seconds since boot**
at main-loop observation/publication, not calendar time or an RF arrival promise.
The component extends the wrapping 32-bit uptime while its normal loop runs.

| Key | Meaning / initial state |
| --- | --- |
| `last_rx` | Last observed 1298 from this source, including rejected frames/copies; unknown until first |
| `last_valid` | Last accepted valid CO2 publication from 1298; unknown until first, never cleared by invalid/rejected input |
| `valid_age` | Seconds since that publication, unknown until first; keeps growing through a gap |
| `rx_interval` | Interval between logical observed 1298 transmissions; unknown until second |
| `valid_interval` | Interval between logical accepted valid measurements; unknown until second |
| `max_valid_interval` | Maximum such interval since boot; unknown until second |
| `valid_count` | Logical accepted valid measurements, including unchanged ppm in a new cycle |
| `invalid_count` | Routed 1298 with invalid value, unsupported length or unsupported index |
| `rejected_count` | This source's 1298 rejected by verb/destination/addressing policy |
| `duplicate_count` | Extra matching copies within 500 ms of the first copy |
| `raw` | Last available observed 1298 payload in uppercase hex, leading zeros retained; at most 64 bytes |
| `last_result` | Last observed classification, independent of freshness and unknown history |
| `status` | Published CO2 state: `never_seen`, `valid`, `stale`, `invalid_value` |
| `last_unknown` | Last valid→NaN transition: sequence, cause, boot seconds, valid age and invalid payload when applicable; retained on recovery |
| `stale_count` | Valid→NaN transitions from timeout only |
| `invalid_unknown_count` | Valid→NaN transitions from accepted invalid values only |
| `last_gap` | Last completed valid→NaN→valid gap duration; unknown until a gap closes |

Counters start at zero. Text payload/history is empty until available. A first
invalid packet sets status `invalid_value` but does not invent a valid→unknown
transition, prior valid age or completed gap. Unsupported and rejected frames
change `last_result` and their counters without changing `status` or normal CO2.
An invalid value during an existing gap may update the current publication
status, but cannot move the original gap start or rewrite `last_unknown`.

Diagnostic counters/intervals use a 32-entry logical-packet cache: same wire
addresses, verb, sequence/header, opcode and payload within **500 ms of the first
copy** is one transmission, regardless of RSSI. Distinct payloads/sequences are
not combined. A copy at 500 ms is a new logical transmission. HA event dedup is
untouched. This diagnostic dedup does **not** suppress normal CO2 publication:
a short RF copy still extends its real freshness. Thus last_valid/valid_age use
actual accepted publications, while valid_interval uses first copies of logical
measurements; small sub-second differences are expected and visible.

Diagnostic values are published only when changed. valid_age updates at receipt
and once every 60 s in loop, including after stale. Counters do not tick every
second. Diagnostics are outside the normal sensor freshness array, so they do
not themselves expire after 30 minutes. Main CO2 is not altered by this feature. The ready examples have no CO2 filters
or transformations. Instrumentation records this component's `publish_state`
calls; an explicitly added ESPHome filter or HA template can independently alter,
delay or discard the value shown downstream. Include such configuration in any
comparison instead of attributing a downstream difference to the panel.

## What the actual data path establishes

`RamsesFrameHandler` validates/decodes RAMSES frames. Its existing callback tries
the shared 16-message RX queue without blocking. `RamsesESPComponent::loop`
drains it and invokes existing message subscribers. The new
`RamsesEntityBase::process_message` hook defaults to the old matches→handler
behavior; `RamsesTelemetry` uses that single callback to observe matching-source
1298 before rejecting a destination or verb. It then uses the shared
`orcon_route_result` and **one** `decode_orcon` result for classification and
normal publication. No second receiver, observer queue, raw parser or CO2
publisher is created. Other entities retain their existing hook behavior.
The checksum-complete frame path resets RX state immediately after delivery;
this audit found no second deliberate delivery on its following trailer. A
nonzero duplicate counter still identifies matching observed copies, not proof
of whether repetition occurred on RF or elsewhere before the subscriber.

For 1298, the shared decoder requires exactly three bytes and index byte 00.
`u16(payload[1:3])` is valid only for `0 < ppm < 0x7FFF`. Accepted 000000,
007FFF and 00FFFF contain a present NaN field: it is immediately published.
A different length/index has no CO2 field: it does not overwrite the old CO2 or
refresh its TTL. A passive RP is rejected even if it contains a valid 506 ppm.
A directed I must target the configured unit; self I must be SRC/absent/SRC.

`RamsesTelemetry::handle_values_` is the normal immediate publication site;
`loop` is the timeout publication site. Transition accounting is attached to
those real NaN publications, not inferred from arbitrary incoming messages.
Only the first valid→NaN in an open gap increments a transition counter. Further
NaNs preserve its start, original cause and sequence. A valid measurement,
even with the old ppm, closes it. Example: valid at boot+0 s, stale at +1800 s,
valid at +2520 s gives valid_interval=2520 s and last_gap=720 s.

RX Raw follows `decode_orcon`'s RX metadata output for every accepted code, not
just 1298. An accepted 31E0 can therefore update RX Raw without touching CO2,
1298 counters, last_valid or its TTL. It does not prove a 1298 was sent/received.

### Observation boundary and queue drops

Only decoded messages reaching this main-loop subscriber can be associated with
a source. RF loss, invalid Manchester/framing/checksum, UART loss or packets
never sent are outside that source's diagnostic counts. A missing 1298 cannot
identify which of these occurred. The optional hub-wide `rx_queue_overflows`
counts decoded frames that could not be queued (full or unavailable queue),
using an atomic counter in the radio callback and main-loop sensor publication
at startup/every 60 s. It is not attributed to either room and changing it does
not prove which opcode/source was lost. Queue capacity and RF protocol are unchanged.

At the audit base, queue failures were silently discarded. Instrumenting that
path fixes an observability gap; it does **not** establish it as the cause of the
reported overnight unknown periods. No causal CO2 data-path defect has yet been
proven. Native comparison tests confirm that enabling diagnostics produces the
same normal CO2 publication sequence, including NaNs, as disabling it.

## Logs and interpreting an overnight trace

At setup, enabled sources log hub, source, unit, passive_only, accept_rp and
`stale_after_ms` once under `orcon_1298`; the two room examples must print
**1800000**. INFO then logs only valid→unknown and recovery, with context,
threshold, valid age, ppm, last result, payload, verb/destination and RX raw when
known. `last_unknown` survives recovery in HA as the most recent transition.

For an intentional short debug session, set `co2_diagnostics.debug: true` in the
room group and enable DEBUG for the `orcon_1298` logger tag. Firmware must be
compiled with DEBUG logging available. The flag defaults false: merely adding
diagnostics will not emit a debug line for every frame. Leave it false for the
24-hour recording; no log window or RX Scope is needed.

| Evidence | Interpretation / next check |
| --- | --- |
| stale_count rises; last_result valid; age reaches threshold | No subsequent accepted valid publication before TTL; examine logical intervals, rejects and uptime |
| invalid_unknown_count rises; raw 000000/007FFF/00FFFF | Accepted invalid value caused immediate unknown, independent of TTL |
| unsupported_length/index; CO2 still valid | A routed 1298 was unsupported; it did not renew freshness or itself publish NaN |
| rejected_rp / wrong_destination | Packet observed from source but deliberately not used; do not enable RP merely to hide gaps |
| 31E0/RX Raw continues; last_rx/valid_count stop | Other traffic was received; 1298 absence versus loss is still unresolved |
| Queue overflow counter rises | Some decoded frames were lost at the shared queue; no source attribution is possible |
| Uptime restarts and counters/history reset | Reboot or new firmware; correlate ESPHome restart/power/network evidence |
| HA gap while ESP status stays valid and no NaN transition | Examine API disconnect, HA unavailable state, Recorder/history and uptime; one ESP trace does not prove an HA defect |

For one panel, graph CO2, its existing RX Raw, valid_age, valid_interval,
max_valid_interval, valid_count, invalid_count, rejected_count, stale_count,
invalid_unknown_count and last_gap. Put status, last_result, raw and last_unknown
on a nearby history/entity card. Add the node's single Uptime and global RX Queue
Overflows graph. Counter increments and retained last_unknown/last_gap make the
last completed gap visible after recovery. Keep Recorder retention/exclusions
consistent and note whether a graph shows **unknown** or **unavailable**.

### 24-hour observation

1. Keep radio settings, controls, HRC polling and panel behavior unchanged. Merge
   only the nested diagnostic blocks, the intended 30 min room thresholds and
   one uptime sensor. Confirm setup metadata and unique entity names.
2. Keep RX Scope off, debug false, probes absent. Record initial uptime/counters
   and the local/HA configuration version. Ensure Recorder includes diagnostics.
3. After 24 hours, compare each room separately: valid intervals, accepted/rejected
   counts, invalid raw values and retained unknown/gap records. Correlate queue
   counter changes, uptime resets and API availability, without assigning RF loss
   to a panel on this evidence alone.
4. If comparing TTLs, replay **the same recorded input**. For unchanged valid
   frames and timeout-only loss, the 30 min gap must be no longer than the 10 min
   gap. Different observation periods do not test that invariant.

## Automated verification

Run in an environment containing ESPHome 2026.12.2, CMake and Ruff:

```sh
cmake -S tests -B /tmp/co2-native
cmake --build /tmp/co2-native -j4
ctest --test-dir /tmp/co2-native --output-on-failure
python tests/test_co2_config.py
esphome config examples/orcon-co2-diagnostics.yaml
esphome compile examples/orcon-co2-diagnostics.yaml
esphome compile examples/esp32devk12.yaml
git diff --check
```

Native tests replay the log strings through `RamsesMessage::from_hgi80`, shared
routing/decoding and real component publication hooks with controlled clocks.
They cover separate rooms/hubs, 533/618 ppm, rejected RP 506, 31E0 every 288 s,
exact 30 min expiry and 42 min recovery, 10/30 min replay, identical ppm renewal,
RF duplicates versus different payloads, invalid values/length/index/verb/address,
initial invalid values, clock rollover, and normal-publication equivalence with
and without diagnostics. Config/codegen tests verify optional/partial text
metrics without a root text_sensor, 1800000 ms, unique registration, no new poll,
no probes and no restored Last Passive RX. RF/HA delivery and the overnight cause
remain board/installation checks, never claims made by these native tests.

Validation on 2026-12-26 used ESPHome 2026.12.2, ESP-IDF 6.1.1 and CMake 4.5.1.
All 18 CTest suites passed, including Co2DiagnosticsTest. Full/compact/partial,
negative and legacy configuration/codegen checks passed, as did the existing
21 polling and 11 legacy Orcon schema checks and prior audit schema checks.
The new full example, a text-only diagnostics subset without API/root text_sensor,
and the previous full esp32devk12 configuration compiled successfully. Ruff and
`git diff --check` passed. Builds and dummy secret fixtures remained under `/tmp`;
ESPHome used its normal tool cache. No push, upload, RF transmission, cherry-pick
or binding change was performed. The 24-hour observation itself remains a real
installation task.

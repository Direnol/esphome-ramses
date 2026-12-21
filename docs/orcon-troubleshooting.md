# CC1101 and Orcon troubleshooting

Use [the ESP32 DevKit V1 example](../examples/orcon-esp32.yaml) with local
`external_components`. Replace both example addresses: `device_address` selects
the installation, and `remote_address` reserves a separate virtual remote. Do not
copy the address of an existing physical remote. Pairing starts only when the
pairing button is pressed; startup never starts pairing or clears bindings.

## Radio configuration

The example uses ESP-IDF, UART1, SCK18/MOSI23/MISO19/CS25, GDO0 TX27 and
GDO2 RX26. `radio_spi_hz` defaults to 10000000 (the original rate),
`frequency_offset_hz` is signed and defaults to 0, and `verify_radio` defaults
to false. The offset range is -1000000 to +1000000 Hz; SPI accepts 100000 to
10000000 Hz. These are top-level options under `ramses_esp`.

RAMSES register loads always start from FREQ `21656A`, with
`round(offset_hz * 65536 / 26000000)` added for the 26 MHz crystal.
+62000 Hz gives `216606`; -62000 Hz gives `2164CE`. Restoring RAMSES after a
custom multiplexer profile reapplies the correction from stock; custom profiles
keep their own frequency. Async UART TX, burst PATABLE loading and the quick
return to RX are retained. `verify_radio: true` reads back FREQ and MDMCFG2
(expected GFSK `10`) and logs expected/actual values, offset and SPI clock.

The 4 MHz SPI / +62000 Hz / GFSK `10` combination is an individual board
adjustment, not a universal Orcon setting. An XOSC measurement using division
/192, /128 and /192 against ESP32 indicated approximately -71 ppm on that board.
Receiving packets and generating valid UART TX did not establish that the HRC
acted on commands. A frequency change and a change from self to broadcast offer
were made together, so their effects were not isolated.

Check wiring and supply before tuning frequency. In the reported installation,
bad jumper wires produced SPI `00` and a 2.25 V supply; replacing them restored
3.23 V. Readback `00`/`FF`, failed register verification, or unstable supply needs
hardware investigation. Readback alone cannot verify RF modulation or reception
by the installation.

## Orcon options

These options belong to `fan: - platform: ramses_devices`, with `scheme: orcon`:

| Option | Values | Default when omitted |
| --- | --- | --- |
| `pairing_offer` | `broadcast`, `self` | `self` |
| `profile` | `vmn_15lf01`, `none` | `none` |
| `command_addressing` | `direct`, `self` | `direct` |

Explicit Orcon options require both a unit and a distinct virtual remote
address. Addresses use `TT:IIIIII`, class 0–63 and ID 0–262143; the broadcast
address cannot be used as a unit or remote. Other vendor schemes retain their
existing payload defaults. The default profile retains the original Orcon
command encoding. `vmn_15lf01` sends low/medium/high/auto as `000104`, `000204`,
`000304`, `000404`. Other presets are rejected by this profile.

`direct` commands use remote/unit/absent addresses; `self` commands use
remote/absent/remote, as observed from the wall panel. Broadcast offers use
remote/63:262142/absent; self offers use remote/absent/remote. Binding tuples
contain the configured remote's three encoded address bytes, never a fixed ID.

Pairing accepts only W 1FC9 addressed to the virtual remote from the selected
unit, with the expected 31D9 and 31DA tuples containing that unit's ID. Late,
truncated, unrelated and mismatched accepts are ignored. Confirmation queue
failure stops pairing. With `vmn_15lf01`, a queued confirmation is followed by
10E0 identification and self-addressed 1060 battery packets, spaced by at least
100 ms in the component loop. A full follow-up queue stops the sequence.
`pairing_timeout` covers the whole sequence. Queue acceptance is not evidence
of successful RF delivery or completed device binding; verify operation at the
unit. No acknowledgement beyond the captured exchange is assumed.

The captured exchange used for native on-air byte regression is:

```text
 I --- 29:205687 63:262142 --:------ 1FC9 024 0022F17723770022F37723776710E0772377001FC9772377
 W --- 32:136559 29:205687 --:------ 1FC9 012 0031D982156F0031DA82156F
 I --- 29:205687 32:136559 --:------ 1FC9 001 00
 I --- 29:205687 32:136559 --:------ 10E0 038 000001C8270A0167FFFFFFFFFFFF110B07E5564D4E2D31354C46303100000000000000000000
 I --- 29:205687 --:------ 29:205687 1060 003 00FF01
```

These IDs are regression fixtures, not configuration recommendations. The VMN
identity is a fixed profile signature; source/destination IDs come from YAML.

Timer payloads observed from a physical panel include 22F3 `00123C01040404`
and `00123C03040404` (60 minutes), `00520D02040404` (13 hours), and
`00520C00040404` (12 hours, mode 0, fans at 0%). Virtual timer transmission has
not been verified; this profile does not expose timer controls.

## Local verification

Run `cmake -S tests -B tests/build`, `cmake --build tests/build -j4`, then
`ctest --test-dir tests/build --output-on-failure`. `RadioSpiTest` models
word-padded DMA receive writes with AddressSanitizer and checks transaction
lengths and positive/negative/zero offsets. Fan tests compare encoded radio
frames with the captured exchange and exercise address/payload rejection,
timeout, queue failures and delayed follow-ups. Protocol tests cover all verbs
through both HGI80 parsing and message builders.

Validate with `esphome config examples/orcon-esp32.yaml` and compile with
`esphome compile examples/orcon-esp32.yaml`. Neither command uploads firmware.
Board verification still requires checking register readback, RF frequency,
modulation, turnaround timing, explicit pairing and the unit's reaction to
commands. Do not infer these from native tests.

See [migration provenance and local validation](orcon-validation.md) for the
imported commit mapping, tool versions and completed checks.

The optional [confirmed Orcon controller](orcon-audit.md) adds experimental timer
buttons, journals and diagnostic RX events without changing the legacy fan profile.

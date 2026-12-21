# Orcon radio migration and local validation

## Provenance

Work branch: `work/orcon-radio`.
Original local main: `af904d82967b5bdc2d939e4b85e76b3b1e14a4eb`.
Fork checkpoint: `a38cd3a109beaf90234d78623bc0e919795047b6`.
Merge base: `8fb3e10a887b1079375cedd44b8fa4c6852cc99a`.

The initial working tree was clean. No AGENTS.md was found in the repository
or its parent repository directory. The sole configured remote was `origin`
(`git@github.com:Direnol/esphome-ramses.git`); no upstream remote was configured.
Remote configuration and main were preserved. Fork heads were fetched from
`https://github.com/avlemos/esphome-ramses.git` into
`refs/remotes/avlemos-review/*`. `git cat-file -e` verified the checkpoint.

`git cherry -v main <checkpoint>` identified exactly two non-equivalent commits.
The reverse topological log and complete diffs were reviewed. Neither commit is
a merge; there are no intervening merge commits to import. Both are required
for the UART radio path and native fan commands. No equivalent or unrelated
commits needed skipping; no conflicts or empty cherry-picks occurred.

| Original commit | Local cherry-pick (`-x`) | Purpose |
| --- | --- | --- |
| `47c08a6f022772e7b1c0f7d735ab75e0e27c2ab2` | `29f59d49f12e30b3c4a0bf42970e1bbf5bbbfe56` | HGI80 parsed verb in radio header |
| `a38cd3a109beaf90234d78623bc0e919795047b6` | `d2776b879f51af10258d3d33a1ef827d6d20b07e` | UART async TX, burst PATABLE, fast RX return |

Before project edits, the imported base built and passed 13/13 native CTest
suites, including 65/65 protocol assertions. A later independent build of a
`git archive d2776b8` snapshot also compiled successfully with ESPHome 2026.12.2
and ESP-IDF 6.1.1 using the minimal legacy YAML described below.

## Additional commits

- `64eb8cc`: fix builder opcode/length metadata overwriting message-type bits;
  test all four on-air verbs. This is separate from the imported HGI80 parser fix.
- `6c4a691`: correct full duplex SPI receive capacity/alignment, expose RAMSES
  offset/SPI/readback options, and test padded DMA writes with AddressSanitizer.
- `cf7bd08`: extend the existing fan with Orcon options and explicit pairing
  checks, identity/battery follow-ups and native/configuration regression tests.
- Documentation/example commit: this report, troubleshooting guide, README link
  and `examples/orcon-esp32.yaml`.

## Final checks (2026-12-21)

- `git diff --check`: passed.
- CMake native build and CTest: 14/14 passed, including ASan RadioSpiTest.
- `python tests/test_orcon_config.py`: 11/11 configuration cases passed.
- `python tests/test_parity_harness.py`: 17/17 Python cases and C++ runner passed.
- `python tests/test_parity_corpus.py`: 10,989 full-corpus frames and 54 variants
  across 24 opcodes passed.
- `python tests/test_parity_corpus_native.py`: 12 semantic corpus cases passed
  (112/112 assertions).
- ESPHome `config` and `compile`: new local example passed on ESP32 DevKit V1,
  ESP-IDF, UART1. Final application size: 492,818 bytes.
- ESPHome `config` and `compile`: minimal legacy local configuration passed,
  with the same ESP32 pins/framework, no fan, and no new radio options. The
  imported snapshot also passed this firmware build (481,778 bytes).

Tools were installed in temporary Python environments, outside the repository:
Python 3.12 / ESPHome 2026.12.2 / ramses_rf 0.60.11, CMake 4.5.1 and AppleClang
21. ESPHome selected ESP-IDF 6.1.1. Build outputs and logs are under `/tmp`;
ESPHome also used its normal user cache. Existing native compiler warnings
include the empty noreturn helper and missing override on the sensor stub.

No firmware upload, radio transmission, automatic pairing, binding reset or
push was performed. Board readback, frequency, signal quality, turnaround,
explicit pairing and actual HRC response remain unverified. Timer transmission
is intentionally not implemented; only observed panel payloads are documented.
See [troubleshooting](orcon-troubleshooting.md) for the actual YAML options and
hardware context.

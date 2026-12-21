"""Exercise the public HRC polling and liveness YAML through ESPHome config.

Run using a Python environment containing ESPHome: python tests/test_hrc_config.py
"""

import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (
    (root / "examples/orcon-polling.yaml")
    .read_text()
    .replace("../components", str(root / "components"))
)
passive = (
    (root / "examples/orcon-passive.yaml")
    .read_text()
    .replace("../components", str(root / "components"))
)
# A second subscriber group must not create another schedule or override it.
duplicate = """  - platform: ramses_devices
    ramses_esp_id: radio
    device_address: "32:136559"
    poll:
      source: "29:205687"
      startup_delay: 10s
      interval: 60s
      timeout: 10s
    supply_temperature:
      name: Duplicate subscriber
"""
cases = [
    ("active HRC and passive rooms", source, True),
    ("unchanged passive config", passive, True),
    (
        "HGI poll source",
        source.replace('source: "29:205687"', 'source: "18:000730"'),
        True,
    ),
    (
        "legacy type sensor",
        source
        + '  - platform: ramses_devices\n    ramses_esp_id: radio\n    device_address: "37:021762"\n    type: co2\n    name: Legacy CO2\n',
        True,
    ),
    (
        "custom periods",
        source.replace("interval: 60s", "interval: 30s").replace(
            "link_timeout: 5min", "link_timeout: 2min"
        ),
        True,
    ),
    ("duplicate consistent poll", source + duplicate, True),
    (
        "duplicate conflicting interval",
        source + duplicate.replace("interval: 60s", "interval: 30s"),
        False,
    ),
    (
        "duplicate conflicting source",
        source + duplicate.replace("29:205687", "29:205688"),
        False,
    ),
    (
        "mixed active and passive",
        source
        + duplicate.replace(
            '    poll:\n      source: "29:205687"\n      startup_delay: 10s\n      interval: 60s\n      timeout: 10s\n',
            "    passive_only: true\n",
        ),
        False,
    ),
    (
        "passive and poll in one group",
        source.replace("    poll:\n", "    passive_only: true\n    poll:\n", 1),
        False,
    ),
    (
        "timeout longer than period",
        source.replace("timeout: 10s", "timeout: 61s"),
        False,
    ),
    ("zero interval", source.replace("interval: 60s", "interval: 0s"), False),
    ("sub-second interval", source.replace("interval: 60s", "interval: 500ms"), False),
    (
        "zero link timeout",
        source.replace("link_timeout: 5min", "link_timeout: 0s"),
        False,
    ),
    (
        "overflow link timeout",
        source.replace("link_timeout: 5min", "link_timeout: 40d"),
        False,
    ),
    (
        "broadcast source",
        source.replace('source: "29:205687"', 'source: "63:262142"'),
        False,
    ),
    (
        "invalid source ID",
        source.replace('source: "29:205687"', 'source: "29:262144"'),
        False,
    ),
    (
        "source equals device",
        source.replace('source: "29:205687"', 'source: "32:136559"'),
        False,
    ),
    (
        "wrong local address",
        source.replace("    poll:\n", '    local_address: "29:205688"\n    poll:\n', 1),
        False,
    ),
    (
        "reject RP disabled",
        source.replace("    poll:\n", "    accept_rp: false\n    poll:\n", 1),
        False,
    ),
    (
        "room polling rejected",
        source.replace('device_address: "32:136559"', 'device_address: "37:021756"', 1),
        False,
    ),
]
with tempfile.TemporaryDirectory() as directory:
    for name, yaml, expected in cases:
        path = Path(directory) / "test.yaml"
        path.write_text(yaml)
        result = subprocess.run(
            [sys.executable, "-m", "esphome", "config", str(path)],
            check=False,
            capture_output=True,
            text=True,
        )
        assert (result.returncode == 0) == expected, (
            name,
            result.stdout,
            result.stderr,
        )
        print(f"PASS: {name}")

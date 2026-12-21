"""Validate complete Orcon registration and its optional/legacy configurations."""

import subprocess
import sys
import tempfile
from pathlib import Path

from ruamel.yaml import YAML

root = Path(__file__).resolve().parents[1]
source = (
    (root / "examples/esp32devk12.yaml")
    .read_text()
    .replace("../components", str(root / "components"))
)
required = [
    "Orcon Bedroom CO2",
    "Orcon Bypass Position",
    "Orcon Exhaust Airflow",
    "Orcon Exhaust Fan Speed",
    "Orcon Exhaust Temperature",
    "Orcon Extract Humidity",
    "Orcon Extract Temperature",
    "Orcon Living Room CO2",
    "Orcon Outdoor Humidity",
    "Orcon Outdoor Temperature",
    "Orcon Supply Airflow",
    "Orcon Supply Fan Speed",
    "Orcon Supply Temperature",
    "Orcon CO2",
    "Orcon Timer Remaining",
]
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory) / "config.yaml"
    (Path(directory) / "secrets.yaml").write_text(
        "wifi_ssid: test-network\nwifi_password: test-password\n"
    )

    def run(text, valid=True):
        path.write_text(text)
        result = subprocess.run(
            [sys.executable, "-m", "esphome", "config", str(path)],
            capture_output=True,
            text=True,
            check=False,
        )
        assert (result.returncode == 0) == valid, result.stdout + result.stderr
        return result.stdout

    loader = YAML(typ="safe")
    loader.constructor.add_constructor(
        "!secret", lambda loader, node: loader.construct_scalar(node)
    )
    validated = loader.load(run(source))
    assert validated["ramses_devices"]["orcon"][0]["mode"]["name"] == "Orcon Mode"
    if len(sys.argv) > 1:
        generated_mode = Path(sys.argv[1]).read_text()
        assert '"Auto"' in generated_mode
    fields = [
        value
        for group in validated["sensor"]
        for value in group.values()
        if isinstance(value, dict) and "name" in value
    ]
    for name in required:
        assert sum(field["name"] == name for field in fields) == 1, name
    if len(sys.argv) > 1:
        import re

        generated = Path(sys.argv[1]).read_text()
        entries = re.findall(
            r'configure_sensor\(([^,]+), ESPHOME_PSTR\("([^"]+)"\)', generated
        )
        identifiers = []
        for name in required:
            matches = [identifier for identifier, label in entries if label == name]
            assert len(matches) == 1, (name, matches)
            identifiers.extend(matches)
        assert len(identifiers) == len(set(identifiers))
    assert (
        next(f for f in fields if f["name"] == "Orcon Supply Airflow")["device_class"]
        == "volume_flow_rate"
    )
    assert (
        next(f for f in fields if f["name"] == "Orcon Supply Temperature")[
            "accuracy_decimals"
        ]
        == 2
    )
    assert validated["ramses_devices"]["orcon"][0]["timer_0"]["disabled_by_default"]
    run(
        source.replace('remote_address: "29:205687"', 'remote_address: "32:136559"'),
        False,
    )
    run(
        source.replace('remote_address: "29:205687"', 'remote_address: "29:205688"'),
        False,
    )
    for field in fields:
        name = field["name"]
        if name not in required:
            continue
        assert field["state_class"] == "measurement"
        if "CO2" in name:
            expected = ("ppm", 0, "carbon_dioxide")
        elif "Temperature" in name:
            expected = ("°C", 2, "temperature")
        elif "Humidity" in name:
            expected = ("%", 0, "humidity")
        elif "Airflow" in name:
            expected = ("m³/h", 1, "volume_flow_rate")
        elif "Timer" in name:
            expected = ("min", 0, "duration")
        else:
            expected = ("%", 1, None)
        assert (
            field.get("unit_of_measurement"),
            field["accuracy_decimals"],
            field.get("device_class"),
        ) == expected, name
    run(source.replace('source: "29:205687"', 'source: "63:262142"', 1), False)
    # No panel means no select/button/journal/event feature registration.
    run(source[: source.index("ramses_devices:\n")])
    # Minimal controls/journals have no API dependency when events are absent.
    minimal = """esphome:
  name: orcon-minimal
esp32:
  board: esp32doit-devkit-v1
  framework:
    type: esp-idf
logger:
external_components:
  - source:
      type: local
      path: COMPONENTS
    components: [ramses_esp, ramses_devices]
ramses_esp:
  id: radio
  sck_pin: 18
  mosi_pin: 23
  miso_pin: 19
  cs_pin: 25
  gdo0_pin: 27
  gdo2_pin: 26
ramses_devices:
  orcon:
    - ramses_esp_id: radio
      device_address: "32:136559"
      remote_address: "29:205687"
      mode:
        name: Mode
""".replace("COMPONENTS", str(root / "components"))
    run(minimal)
    run(
        minimal + "      diagnostics:\n        rx_scope:\n          name: Scope\n",
        False,
    )
print(
    "PASS: all 15 sensors, metadata, unique IDs, optional controls, API dependency and negative configurations"
)

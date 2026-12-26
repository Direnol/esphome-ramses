"""Validate opt-in CO2 diagnostics and the generated per-source publishers."""

import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (
    (root / "examples/orcon-co2-diagnostics.yaml")
    .read_text()
    .replace("../components", str(root / "components"))
)
compact = (
    (root / "examples/orcon-co2-diagnostics-compact.yaml")
    .read_text()
    .replace("../components", str(root / "components"))
)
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

    run(source)
    run(compact)
    run(source.replace('    co2:\n      name: "Orcon Bedroom CO2"\n', ""), False)
    run(source.replace("      last_rx:\n", "      not_a_metric:\n", 1), False)
    run(source.replace('"37:021761"', '"37:021756"'), False)
    legacy = (
        (root / "examples/orcon-passive.yaml")
        .read_text()
        .replace("../components", str(root / "components"))
    )
    run(legacy)
    # Text-only diagnostic subset works without a root text_sensor or native API.
    minimal = compact[: compact.index("wifi:\n")]
    minimal = minimal.replace('  - platform: uptime\n    name: "Orcon Uptime"\n', "")
    run(minimal)
    # Codegen is the same command ESPHome uses for firmware, not a bespoke generator.
    run(source)
    env = os.environ.copy()
    env["ESPHOME_BUILD_PATH"] = str(Path(directory) / "build")
    result = subprocess.run(
        [sys.executable, "-m", "esphome", "compile", "--only-generate", str(path)],
        env=env,
        capture_output=True,
        text=True,
        check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    generated = (Path(directory) / "build/esp32devk12/src/main.cpp").read_text()
    assert generated.count("set_stale_after(1800000)") == 2
    assert generated.count("enable_co2_diagnostics()") == 2
    assert generated.count("set_co2_number(") == 26
    assert generated.count("set_co2_text(") == 8
    assert generated.count("set_poll(") == 1
    assert "add_probe(" not in generated and "Orcon Last Passive RX" not in generated
    assert generated.count('Orcon Uptime"') == 1
    registrations = re.findall(r"configure_(?:sensor|text_sensor)\(([^,]+),", generated)
    assert len(registrations) == len(set(registrations))
print(
    "PASS: full/compact/partial/no-API/legacy schemas, negative cases and actual codegen"
)

"""Validate Orcon YAML options through ESPHome's real configuration loader.

Run with the Python environment that contains ESPHome:
    python tests/test_orcon_config.py
"""
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (root / "examples/orcon-esp32.yaml").read_text().replace(
    "../components", str(root / "components")
)
cases = [
    ("new", source, True),
    ("self and no identity", source.replace("pairing_offer: broadcast", "pairing_offer: self")
     .replace("profile: vmn_15lf01", "profile: none")
     .replace("command_addressing: direct", "command_addressing: self"), True),
    ("negative offset", source.replace("frequency_offset_hz: 62000", "frequency_offset_hz: -62000"), True),
    ("zero offset", source.replace("frequency_offset_hz: 62000", "frequency_offset_hz: 0"), True),
    ("bad class", source.replace("32:123456", "64:123456"), False),
    ("bad ID", source.replace("29:123457", "29:262144"), False),
    ("same address", source.replace("29:123457", "32:123456"), False),
    ("bad address", source.replace("29:123457", "29:123457oops"), False),
    ("wrong scheme", source.replace("scheme: orcon", "scheme: itho"), False),
    ("missing remote", source.replace('    remote_address: "29:123457"', '    # remote_address: "29:123457"'), False),
]
legacy = "\n".join(line for line in source.splitlines() if not any(
    key in line for key in ("frequency_offset_hz:", "radio_spi_hz:", "verify_radio:",
                            "pairing_offer:", "profile:", "command_addressing:")
)) + "\n"
cases.append(("legacy defaults", legacy, True))
with tempfile.TemporaryDirectory() as directory:
    for name, yaml, expected in cases:
        path = Path(directory) / "test.yaml"
        path.write_text(yaml)
        result = subprocess.run([sys.executable, "-m", "esphome", "config", str(path)],
                                capture_output=True, text=True)
        assert (result.returncode == 0) == expected, (name, result.stdout, result.stderr)
        print(f"PASS: {name}")

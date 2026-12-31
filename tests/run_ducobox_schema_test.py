#!/usr/bin/env python3
"""Validate local enrollment profiles with installed ESPHome, without building firmware."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--python", default=sys.executable, help="Python with ESPHome installed")
arguments = parser.parse_args()
components = Path(__file__).resolve().parent.parent / "components"
with tempfile.TemporaryDirectory(prefix="ducobox-schema-") as temporary:
    configuration = Path(temporary) / "profile.yaml"
    for profile in (None, "legacy_co2", "rf_battery", "unknown_profile"):
        profile_line = f"  enrollment_profile: {profile}\n" if profile else ""
        configuration.write_text(f"""esphome:
  name: ducobox-schema-test
esp8266:
  board: esp01_1m
external_components:
  - source:
      type: local
      path: {components}
    components: [ducobox]
spi:
  clk_pin: GPIO14
  mosi_pin: GPIO13
  miso_pin:
    number: GPIO12
    allow_other_uses: true
ducobox:
  id: ducobox_unit
{profile_line}  radio:
    cs_pin: GPIO15
    gdo2_pin: GPIO5
    miso_pin:
      number: GPIO12
      allow_other_uses: true
""")
        result = subprocess.run(
            [arguments.python, "-m", "esphome", "config", str(configuration)],
            capture_output=True, text=True,
        )
        output = result.stdout + result.stderr
        if profile == "unknown_profile":
            assert result.returncode != 0 and "enrollment_profile" in output, output
        else:
            assert result.returncode == 0, output
            expected = profile or "legacy_co2"
            assert f"enrollment_profile: {expected}" in output, output
        print(f"PASS: enrollment_profile {profile or '(default legacy_co2)'}")

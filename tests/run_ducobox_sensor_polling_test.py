#!/usr/bin/env python3
"""Run sensor polling regressions with host-only ESPHome/parent test doubles.

Copies the production sensor sources unchanged into a temporary include tree.
No firmware build, radio, USB, or installed ESPHome package is used.
"""
import ast
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


TESTS = Path(__file__).resolve().parent
SENSORS = TESTS.parent / "components/ducobox/sensor"


def main():
    # Check the codegen bases and per-sensor configurable polling defaults.
    schema = ast.parse((SENSORS / "__init__.py").read_text())
    class_calls = [node for node in ast.walk(schema) if isinstance(node, ast.Call)
                   and isinstance(node.func, ast.Attribute) and node.func.attr == "class_"]
    assert len(class_calls) == 4
    for call in class_calls:
        assert ast.unparse(call.args[-1]) == "cg.PollingComponent"
    extensions = [node for node in ast.walk(schema) if isinstance(node, ast.Call)
                  and isinstance(node.func, ast.Attribute) and node.func.attr == "extend"]
    assert len(extensions) == 4
    for extension in extensions:
        assert ast.unparse(extension.args[0]) == "cv.polling_component_schema('5s')"

    with tempfile.TemporaryDirectory(prefix="ducobox-sensor-polling-") as temporary:
        build = Path(temporary)
        files = {
            "esphome/core/component.h": """#pragma once
namespace esphome {
class Component {
 public:
  virtual ~Component() = default;
  virtual void setup() {}
  virtual void dump_config() {}
};
class PollingComponent : public Component {
 public:
  virtual void update() = 0;
};
}
""",
            "esphome/core/log.h": """#pragma once
#define ESP_LOGCONFIG(tag, ...) ((void) (tag))
#define LOG_SENSOR(...) ((void) 0)
""",
            "esphome/components/sensor/sensor.h": """#pragma once
namespace esphome { namespace sensor {
class Sensor {
 public:
  float raw_state{0};
  unsigned publications{0};
  float get_raw_state() const { return raw_state; }
  bool has_state() const { return publications != 0; }
  void publish_state(float value) { raw_state = value; ++publications; }
};
}}
""",
            "components/ducobox/ducobox.h": """#pragma once
#include <cstdint>
namespace esphome { namespace ducobox {
class DucoboxComponent {
 public:
  uint32_t received{0};
  uint32_t sent{0};
  float rssi{0};
  uint8_t lqi{0};
  uint32_t get_messages_received() const { return received; }
  uint32_t get_messages_sent() const { return sent; }
  float get_last_rssi() const { return rssi; }
  uint8_t get_last_lqi() const { return lqi; }
};
}}
""",
        }
        for relative, content in files.items():
            target = build / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(content)
        destination = build / "components/ducobox/sensor"
        destination.mkdir()
        for name in ("ducobox_sensor.cpp", "ducobox_sensor.h"):
            shutil.copyfile(SENSORS / name, destination / name)
        executable = build / "sensor_polling_test"
        subprocess.run([
            os.environ.get("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
            "-I", str(build), str(TESTS / "ducobox_sensor_polling_test.cpp"),
            str(destination / "ducobox_sensor.cpp"), "-o", str(executable),
        ], check=True)
        subprocess.run([str(executable)], check=True)
    print("PASS: sensor polling regressions and codegen schema checks")


if __name__ == "__main__":
    main()

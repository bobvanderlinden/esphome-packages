#!/usr/bin/env python3
"""Build the actual Duco radio with real ESPHome host headers, HAL and SPI."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--esphome-root", type=Path,
                        help="Directory containing the installed esphome package")
    parser.add_argument("--debug-logging", action="store_true",
                        help="Also execute register reads inside ESP_LOGD diagnostic arguments")
    arguments = parser.parse_args()
    tests = Path(__file__).resolve().parent
    root = arguments.esphome_root
    if root is None:
        candidates = sorted((tests.parent.parent / "esphome-ducobox/.venv/lib").glob("python*/site-packages"))
        root = next((candidate for candidate in candidates
                     if (candidate / "esphome/core/component.h").exists()), None)
    if root is None:
        parser.error("Pass --esphome-root pointing to site-packages")
    root = root.resolve()
    with tempfile.TemporaryDirectory(prefix="ducobox-radio-") as temporary:
        build = Path(temporary)
        defines = build / "esphome/core/defines.h"
        defines.parent.mkdir(parents=True)
        defines.write_text('''#pragma once
#include "esphome/core/macros.h"
#define ESPHOME_THREAD_MULTI_ATOMICS
#define ESPHOME_COMPONENT_COUNT 1
#define USE_ESPHOME_HOST_MAC_ADDRESS {0, 0, 0, 0, 0, 0}
''')
        sources = [tests / "radio_transmit_test.cpp",
                   tests.parent / "components/ducobox/duco_radio.cpp",
                   tests / "radio_host_support.cpp"]
        sources += [root / "esphome" / source for source in
                    ["core/component.cpp", "core/helpers.cpp", "core/gpio.cpp",
                     "components/host/hal.cpp", "components/host/helpers.cpp", "components/spi/spi.cpp"]]
        # Recent ESPHome versions moved allocating formatting helpers here.
        allocation_helpers = root / "esphome/core/alloc_helpers.cpp"
        if allocation_helpers.exists():
            sources.append(allocation_helpers)
        executable = build / "radio_transmit_test"
        command = [os.environ.get("CXX", "g++"), "-std=c++20", "-g", "-O1",
                   "-fno-omit-frame-pointer", "-fsanitize=address,undefined",
                   "-fno-sanitize-recover=all", "-ffunction-sections", "-fdata-sections",
                   "-DUSE_HOST", "-I", str(build), "-I", str(root),
                   *map(str, sources), "-Wl,--gc-sections", "-o", str(executable)]
        if arguments.debug_logging:
            command.insert(1, "-DESPHOME_LOG_LEVEL=5")
        print(shlex.join(command), flush=True)
        subprocess.run(command, check=True)
        subprocess.run([str(executable)], check=True, timeout=15)
        print("PASS: AddressSanitizer + UndefinedBehaviorSanitizer")


if __name__ == "__main__":
    main()

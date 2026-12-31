#!/usr/bin/env python3
"""Compile real DucoboxFan/FanCall and protocol sources for host-only regressions."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--esphome-root", type=Path, help="Directory containing the esphome package")
    arguments = parser.parse_args()
    tests = Path(__file__).resolve().parent
    root = arguments.esphome_root
    if root is None:
        candidates = sorted((tests.parent.parent / "esphome-ducobox/.venv/lib").glob("python*/site-packages"))
        root = next((candidate for candidate in candidates if (candidate / "esphome/core/component.h").exists()), None)
    if root is None:
        parser.error("Pass --esphome-root pointing to site-packages")
    root = root.resolve()
    with tempfile.TemporaryDirectory(prefix="ducobox-fan-") as temporary:
        build = Path(temporary)
        defines = build / "esphome/core/defines.h"
        defines.parent.mkdir(parents=True)
        defines.write_text("""#pragma once
#include "esphome/core/macros.h"
#define ESPHOME_THREAD_MULTI_ATOMICS
#define ESPHOME_COMPONENT_COUNT 1
""")
        sources = [
            tests / "ducobox_fan_test.cpp",
            tests.parent / "components/ducobox/fan/ducobox_fan.cpp",
            tests.parent / "components/ducobox/ducobox.cpp",
            tests / "host_support.cpp",
        ]
        sources += [root / "esphome" / source for source in [
            "components/fan/fan.cpp", "core/entity_base.cpp", "core/component.cpp",
            "core/helpers.cpp", "components/host/hal.cpp", "components/spi/spi.cpp",
        ]]
        executable = build / "ducobox_fan_test"
        command = [
            os.environ.get("CXX", "g++"), "-std=c++20", "-g", "-O1",
            "-fno-omit-frame-pointer", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-ffunction-sections", "-fdata-sections", "-DUSE_HOST",
            "-I", str(build), "-I", str(root), *map(str, sources),
            "-Wl,--gc-sections", "-o", str(executable),
        ]
        print(shlex.join(command), flush=True)
        subprocess.run(command, check=True)
        subprocess.run([str(executable)], check=True)
    print("PASS: DucoboxFan host regressions (AddressSanitizer + UndefinedBehaviorSanitizer)")


if __name__ == "__main__":
    main()

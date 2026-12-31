# Host regression tests

From the sibling `esphome-ducobox` checkout, run:

```sh
python3 ../esphome-packages/tests/run_ducobox_protocol_test.py
```

Or specify an installed ESPHome package directory explicitly:

```sh
python3 tests/run_ducobox_protocol_test.py --esphome-root /path/to/venv/lib/python3.14/site-packages
```

Requires Python 3 and g++ with C++20, AddressSanitizer and UndefinedBehaviorSanitizer support. `CXX` can select another compiler. The runner prints its build command, builds in a temporary directory, runs the assertion-based tests, and removes the build directory. Compiler errors, failed assertions and sanitizer errors fail the runner.

The build uses the installed ESPHome headers and actual component, helpers, host HAL and SPI runtime sources. A small generated `defines.h` replaces ESPHome's IDE-only feature configuration. Logging defaults to disabled. `host_support.cpp` supplies an explicitly enabled in-memory packet collector with injected transmit errors. It replaces `DucoRadio::transmit_packet`; the real radio driver is not linked. All other radio methods and preference methods abort. Tests never call component setup. Persistence, actual radio transmission and firmware setup are not tested. No USB, network, or preference files are accessed.

Enrollment regressions call production `start_join()` and process JOIN2 to exercise production JOIN3 transmission. They check exact default legacy and battery JOIN1 payloads with the gateway's own identity, complete captured JOIN2/3/4 formats with identity-safe substitutions, counter progression and wrap, strict assignment rejection, retry ACKs, transmit errors, requested parameter `0005`, and profile-specific Auto RX/TX including permanent and subscription paths. Fixtures come from CRC-valid packets in `decode-91.json` and `decode-92.json` from the battery re-enrollment capture. Tests consume payloads after the radio's CRC check, not raw RF or CRC bytes.

## Fan regressions

From the sibling `esphome-ducobox` checkout:

```sh
python3 ../esphome-packages/tests/run_ducobox_fan_test.py
```

The fan runner also accepts `--esphome-root /path/to/site-packages` and `CXX`. It builds the unchanged production `fan/ducobox_fan.cpp` and `ducobox.cpp`, installed ESPHome `fan.cpp` and host runtime sources, and the existing `host_support.cpp` recording transport. It runs with AddressSanitizer and UndefinedBehaviorSanitizer in a temporary directory. No source-text checks or fan/parent doubles replace these implementations.

Tests perform real `FanCall`s with validated presets and assert exactly one captured request and its full command payload. They cover:

- State-only Off selects Away (`07 | 08 = 0F`). State-only On selects Auto (`01 | 08 = 09` for RF battery, `00 | 08 = 08` for default legacy), regardless of the confirmed mode.
- On and Off clear the outgoing permanent flag, including when the confirmed mode is permanent manual.
- Explicit presets override either binary state. On+High, Off+Auto and On+Not Home each send one request. All manual, permanent manual, Auto and Not Home presets are tested alone and with both binary states.
- Requests leave confirmed state unchanged. Production confirmation decoding and the fan's registered callback publish Auto, manual and permanent manual as on, and Not Home as off, with the matching preset. Duplicate confirmations do not republish. Empty calls and calls without a parent send nothing.

A test subclass initializes an in-memory joined parent, releases outbox slots between independent requests, and feeds command bytes to the protected production confirmation decoder. Only fan setup runs. Fan persistence is disabled with `NO_RESTORE`; protocol and radio setup never run. Process-lifetime fixtures remain rooted without teardown, matching ESPHome's lifetime allocations for preset lists and callback contexts. Leak detection remains enabled. The real radio driver is not linked, and the existing host double aborts on hardware or preference access. No device, API, Home Assistant, RF or network actions occur.

## Schema checks

Schema checks use an installed ESPHome without downloading components or building firmware:

```sh
../esphome-ducobox/.venv/bin/python tests/run_ducobox_schema_test.py
```

They validate the default and both explicit profiles, and reject an unknown profile.

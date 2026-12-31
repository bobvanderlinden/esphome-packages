# Radio host tests

Run from the sibling `esphome-ducobox` checkout:

```sh
python3 ../esphome-packages/tests/radio_run_host_tests.py
```

Use `--debug-logging` to execute diagnostic register reads inside logging arguments as well. Use `--esphome-root /path/to/site-packages` to select another installed ESPHome package. Requires Python 3 and a C++20 compiler with AddressSanitizer and UndefinedBehaviorSanitizer. `CXX` selects the compiler. Builds happen in a temporary directory that is removed on exit. The executable has a 15-second timeout.

The runner compiles the actual `components/ducobox/duco_radio.cpp`, not a copy or replacement implementation. It uses the installed ESPHome component, helpers, host HAL and SPI sources and headers. Only generated feature defines, application loop-removal bookkeeping, a no-op logging sink, GPIO pins and the SPI delegate are test support. No USB, network, preferences, firmware builds or flashes are involved. Existing test support is not linked or changed.

`TestRadio` exposes the inherited `delegate_` member. The mock delegate records every transaction, drives fake CS through ESPHome's base delegate, and supplies CC1101 status responses. Assertions check balanced CS, exact non-read transaction order, FIFO burst command, length and payload. Diagnostic register reads are accepted independently of ordering. Logging defaults to disabled, like the existing protocol runner.

Fourteen test groups cover:

- Exact golden JOIN1 FIFO bytes `0C 01 00 00 7C 3E 08 02 01 00 00 00 0C`, preceded by burst command `7F`.
- Successful transmission already in RX on the first completion poll.
- Intermediate TX state followed by RX.
- Valid payload lengths 9 and 32, with exact FIFO lengths and contents.
- IDLE timeout, with no FIFO load or STX before recovery.
- Completion timeout while remaining in TX.
- RX completion with nonempty TX FIFO.
- Rejection of lengths 0, 1, 8, 33, 255 and 256 without SPI activity.
- MISO readiness timeout, failed-component state, CS release and no later SPI activity.
- Caller-enabled receive-only mode, with zero SPI transactions, CS changes or MISO reads for blocked sends.
- Successful receive-only tuning at `0x21655C`, `0x2165AD` and `0x2165FE`, including FREQ register readback and persistent TX blocking.
- Rejection below and above the inclusive `0x21655C..0x2165FE` schema range, including large integers, both before and after TX is blocked. Invalid tuning leaves the stored frequency unchanged, performs no SPI and blocks later TX.
- Calibration timeout, RX recovery and a subsequent successful tune, with TX blocked throughout.

The tuning mock stores FREQ2/FREQ1/FREQ0 writes and returns them on reads. SCAL enters a calibration state before reaching IDLE, or stays there for the timeout scenario. Successful tuning checks the complete transaction and state sequence: SIDLE, confirmed IDLE, three FREQ writes, SCAL, confirmed IDLE, recovery SIDLE with IDLE confirmation, SFRX, SRX and confirmed RX. No TX FIFO load, flush or STX is permitted in tuning. Blocked-send checks cover every valid payload length and malformed lengths.

The runner also links `core/alloc_helpers.cpp` when present in the selected ESPHome installation, so debug logging uses the real hex formatting implementation.

Each recoverable timeout must issue SIDLE, confirm IDLE, flush RX and enter RX. A subsequent transmission must succeed. Tests use real monotonic host time for timeout paths. Sanitizer errors, failed assertions and compiler errors fail the runner.

This is behavioral coverage, not a measured line/branch coverage percentage. Initialization, receive packet parsing, physical SPI timing, RF behavior and hardware recovery are outside this suite. GPIO modes are fake; application loop-removal bookkeeping is a no-op because no application event loop runs.

# ESPHome packages

External ESPHome components. The Ducobox component controls Duco ventilation through an 868 MHz CC1101.

## Ducobox

Tested with ESPHome 2026.9.1, Arduino ESP8266 3.1.2, and a 4 MB ESP8266 gateway. The component uses ESPHome SPI directly. It does not depend on ESPHome's stock CC1101 component or on the ESPEasy runtime.

The radio driver preserves the original [Ducobox ESPEasy plugin](https://github.com/arnemauer/Ducobox-ESPEasy-Plugin) register configuration and GDO2 wiring. Its protocol is derived from Arne Mauer's DucoCC1101 implementation.

Use the package from a local checkout:

```yaml
packages:
  ducobox: !include ../esphome-packages/ducobox.yaml

spi:
  clk_pin: GPIO14
  mosi_pin: GPIO13
  miso_pin:
    number: GPIO12
    allow_other_uses: true
  interface: hardware

ducobox:
  id: ducobox_unit
  radio:
    cs_pin: GPIO15
    gdo2_pin: GPIO5
    miso_pin:
      number: GPIO12
      allow_other_uses: true

fan:
  - platform: ducobox
    name: Ventilation
    ducobox_id: ducobox_unit

button:
  - platform: ducobox
    ducobox_id: ducobox_unit
    join:
      name: Join
    disjoin:
      name: Disjoin
      disabled_by_default: true
```

`ducobox.enrollment_profile` accepts `legacy_co2` (default) or `rf_battery`:

```yaml
ducobox:
  id: ducobox_unit
  enrollment_profile: rf_battery
  radio: # Use the radio pins shown above.
    cs_pin: GPIO15
    gdo2_pin: GPIO5
    miso_pin:
      number: GPIO12
      allow_other_uses: true
```

`legacy_co2` keeps the original enrollment and mode encoding unchanged. The opt-in `rf_battery` profile follows observed CRC-valid RF_BATTERY enrollment: JOIN1 contains only device byte `08`, JOIN3 uses device byte `08` and an incrementing 1..15 counter, outgoing sender RSSI (including ACKs) is `FF`, and requested parameter `0005` returns `000F` instead of `0011`. Battery Auto uses wire mode `01` (a normal set-mode request has byte `09`) and maps received mode `01` to internal Auto. This also applies to permanent-mode and subscription messages.

Battery assignment ACKs use the newly assigned endpoint as original source, matching the captured controller. A failed assignment ACK does not complete enrollment; a repeated valid assignment can be acknowledged later.

Both profiles retain this gateway's existing join identity `00007C3E`. They do not copy the captured physical controller identity. JOIN4 still requires the matching network, gateway identity, and full assignment data; a data-free addressed type `04` is a removal message, not an assignment. This profile is based on captures, not a claim that every battery-controller function is implemented. Other parameter responses remain unchanged. Host tests cover packet encoding and parsing. Enrollment has also succeeded on one DucoBox Silent, with a gateway-specific identity; its saved connection survived firmware upload and reboot. A user-authorized High request was acknowledged by that master, followed by its HIGH confirmation and the gateway's updated fan state.

Radio configuration also accepts `frequency_word` (default `0x2165AD`, nominal 868.326447 MHz) within `0x21655C`–`0x2165FE`. This is the CC1101 frequency register word, not Hertz. `receive_only: true` blocks every transmission. The runtime `tune_receive_frequency()` method also blocks transmissions before retuning, even if validation or calibration fails. These options are for a controlled receive-only frequency experiment; they do not determine automatically which frequency a particular Duco network uses.

`tx_power` accepts `-20dBm`, `-15dBm`, `-10dBm`, `0dBm`, `5dBm` or `10dBm` (default, the original setting). More is not better: with the gateway receiving the DucoBox at about -58 dBm, the DucoBox acknowledged only about 1 in 5 messages at `10dBm`, and nearly all of them from `-20dBm` up to `5dBm`. Lower it when requests need many retries.

A ventilation request that is not acknowledged is repeated for about 35 seconds. A newer request or a mode change made on another panel ends it. The mode follows changes made on other panels too. After a restart the gateway shows the last mode it knew, because the DucoBox does not report it on request; a change made while the gateway was off shows only at the next change.

The two MISO declarations refer to one wire. The radio reads MISO for the CC1101 ready handshake without changing the SPI pin mode. Connect physical GDO2 to GPIO5, leave GDO0 unconnected, and power the CC1101 at 3.3 V. GPIO15 must retain its ESP8266 boot pull-down.

The optional Ducobox platforms are:

- `binary_sensor`: `request_failed`, on after a ventilation request was never acknowledged, until a later one succeeds.
- `switch`: `installer_mode`.
- `number`: `temperature`, `override_percentage`.
- `sensor`: `rssi`, `lqi`, `messages_received`, `messages_sent`.
- `text_sensor`: `status`.

Each platform takes `ducobox_id: ducobox_unit`; each listed entity accepts the usual ESPHome entity configuration.

Put the ventilation unit into installer/pairing mode, then press Join. Status becomes `Connected` after joining. The network ID and address persist across reboots. Existing ESPEasy pairing settings are not imported. Join does nothing if already paired.

Fan off selects Not Home (Away), not stopping ventilation. Fan on selects Auto. Only Not Home reports off; Auto and all manual modes report on. An explicit preset takes precedence over on/off when both appear in one call. Presets select automatic or manual ventilation modes. Override percentage is a requested override, not a measured speed. Temperature is a configured controller value, not a physical measurement. Unavailable measurements requested through Duco's parameter protocol return zero.

Statistics sensors poll every five seconds by default; set `update_interval` on an individual sensor to change it. RSSI/LQI remain unknown until a packet arrives. Counters start at zero.

The transport uses 30/32 sync detection, variable-length packets up to 32 bytes, CRC and appended RSSI/LQI. It bounds radio waits and checks packet/command sizes. No pin rewiring is required for the documented ESPEasy gateway.

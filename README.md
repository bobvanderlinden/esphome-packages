# ESPHome Packages

Custom ESPHome components and packages.

## Components

### ducobox

Component for controlling Ducobox ventilation units via RF (CC1101).

**Dependencies:** Requires the `cc1101` component from ESPHome.

## Usage

Add the following to your ESPHome configuration to use the ducobox component:

```yaml
packages:
  ducobox: github://bobvanderlinden/esphome-packages/ducobox.yaml@main
```

Then configure the component:

```yaml
cc1101:
  id: rf_module
  cs_pin: GPIO5
  gdo0_pin: GPIO4
  frequency: 868.326447MHz
  modulation_type: GFSK
  symbol_rate: 38383.5
  fsk_deviation: 20.6kHz
  filter_bandwidth: 101.5625kHz
  sync_mode: "16/16"
  sync1: 0xD3
  sync0: 0x91
  packet_mode: true
  packet_length: 32
  crc_enable: true
  num_preamble: 2
  whitening: false

ducobox:
  id: ducobox_unit
  cc1101_id: rf_module

fan:
  - platform: ducobox
    name: "Ducobox Ventilation"
    ducobox_id: ducobox_unit

button:
  - platform: ducobox
    ducobox_id: ducobox_unit
    join:
      name: "Ducobox Join"
    disjoin:
      name: "Ducobox Disjoin"

switch:
  - platform: ducobox
    ducobox_id: ducobox_unit
    installer_mode:
      name: "Ducobox Installer Mode"

number:
  - platform: ducobox
    ducobox_id: ducobox_unit
    temperature:
      name: "Ducobox Temperature"
    override_percentage:
      name: "Ducobox Override %"

sensor:
  - platform: ducobox
    ducobox_id: ducobox_unit
    rssi:
      name: "Ducobox RSSI"
    lqi:
      name: "Ducobox LQI"
    messages_received:
      name: "Ducobox Messages Received"
    messages_sent:
      name: "Ducobox Messages Sent"

text_sensor:
  - platform: ducobox
    ducobox_id: ducobox_unit
    status:
      name: "Ducobox Status"
```

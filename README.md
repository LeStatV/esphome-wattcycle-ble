# esphome-wattcycle-ble
WattCycle BLE BMS implementation for ESPHome.

This is a fork of [frabnet/esphome-wattcycle-ble](https://github.com/frabnet/esphome-wattcycle-ble) by Frab, who wrote the component. It adds balancing, protections, configured limits, charge and discharge switches, and handling for more firmware versions. YAML written for the original keeps working.

Tested with (original): ESPHome 2026.4.3, ESP32 WT32-ETH01, WattCycle 12V 100Ah Deep Cycle Trolling Motor Battery.\
Tested with (this fork): ESPHome 2026.12.2, SMLIGHT SLZB-MR4U, WattCycle 48V 100Ah rack battery with a TDT 1001 BMS (firmware `1001_10016SW11L0829`). Live readings, status and limits come through. The balancing readings are still being checked. See [What is confirmed](#what-is-confirmed).

It should work with WattCycle Bluetooth batteries that have a TDT BMS (Bluetooth service `FFF0`). WattCycle also sells packs with JBD and JK boards, and those speak another protocol.

# Features
Supports multiple batteries. Every entity is optional, and a reading that your battery doesn't send stays unknown.

**Live readings**
- `battery_voltage` Total battery voltage, in V
- `battery_current` Battery current, in A, positive while charging
- `battery_power` Calculated power, in W
- `soc` State of charge, in %
- `remaining_ah` Remaining capacity, in Ah
- `total_ah` Total/full charge capacity, in Ah
- `design_ah` Nominal design capacity, in Ah
- `cycles` Number of battery cycles
- `mos_temperature` MOS/BMS temperature
- `pcb_temperature` PCB/BMS temperature
- `cell_spread_mv` Max-min difference between cells, in mV
- `cells_v` List of individual cell voltages, in V
- `cell_temps` List of cell/probe temperatures, in °C

**Balancing**
- `balancing` On while any cell is balancing
- `balancing_cells` The cells that are balancing, like `1, 3`, or `none`
- `cells_balancing` List of on/off sensors, one per cell
- `balance_current` Balancing current, in A
- `balance_start_voltage` Cell voltage from which balancing may start, in V
- `balance_start_diff_mv` Cell difference from which balancing starts, in mV

**Status**
- `battery_mode` `standby`, `charging` or `discharging`
- `problem` On while a protection or a fault is active
- `warning` On while a warning is active
- `protections`, `warnings`, `faults` What is active, in words, or `none`
- `charge_mosfet`, `discharge_mosfet` Whether the BMS allows charging and discharging

**Health and history**
- `soh` State of health, in %
- `cumulative_ah` Cumulative capacity, in Ah
- `remaining_time` Remaining time, in minutes
- `protection_count` Number of protection events

**Limits configured in the BMS** (read only)
- `cell_overvoltage_limit`, `cell_overvoltage_recovery`
- `cell_undervoltage_limit`, `cell_undervoltage_recovery`
- `pack_overvoltage_limit`, `pack_overvoltage_recovery`
- `pack_undervoltage_limit`, `pack_undervoltage_recovery`
- `charge_current_limit`, `discharge_current_limit`, `discharge_current_limit_2`
- `charge_high_temp_limit`, `charge_high_temp_recovery`
- `charge_low_temp_limit`, `charge_low_temp_recovery`
- `discharge_high_temp_limit`, `discharge_high_temp_recovery`
- `discharge_low_temp_limit`, `discharge_low_temp_recovery`
- `mos_high_temp_limit`, `mos_high_temp_recovery`
- `sleep_timeout`, in minutes

**Identity**
- `model_or_fw` Model or firmware reported by the BMS
- `manufacturer` Manufacturer field, if provided by the BMS
- `serial` Serial or identification field of the BMS
- `hardware_version` Hardware version, on newer firmware

**Switches**
- `charge_switch`, `discharge_switch` Turn charging and discharging on or off. [Read this first](#charge-and-discharge-switches).

**Settings you can change**
- `balance_start_voltage_number`, `balance_start_diff_mv_number` Cell voltage and cell difference at which balancing starts. [Read this first](#balancing-settings).

# How to use

## 1. Enable external component

```yaml
external_components:
  - source: github://LeStatV/esphome-wattcycle-ble
```

## 2. Setup BLE connection

```yaml
# BLE tracker
esp32_ble_tracker:

# BLE client
ble_client:
  - mac_address: "C0:D6:XX:XX:XX:XX"
    id: wattcycle_ble_client_batt1

# Optional: switch to enable/disable connection
switch:
  - platform: ble_client
    ble_client_id: wattcycle_ble_client_batt1
    name: "BATT1 BLE Connection"
    restore_mode: RESTORE_DEFAULT_ON
```

The battery accepts one Bluetooth connection at a time, so close the WattCycle app first.

## 3. Expose desired entities
```yaml
wattcycle_ble:
  - ble_client_id: wattcycle_ble_client_batt1
    update_interval: 10s
    battery_voltage:
      name: "BATT1 Voltage"
    battery_current:
      name: "BATT1 Current"
    battery_power:
      name: "BATT1 Power"
```
`demo.yaml` shows two 12 V batteries. `demo-48v.yaml` shows every reading for a 16-cell rack battery.

## Options

| Option | Default | |
|---|---|---|
| `update_interval` | `10s` | How often live readings and status are read |
| `poll_offset` | `0s` | Extra delay before the first read, to stagger several batteries |
| `settings_interval` | `1h` | How often the configured limits are read. They are also read after each connection |
| `availability_timeout` | three updates, at least `60s` | Readings turn unknown after this long without a reply. `0s` keeps the last value, as the original did |
| `diagnostics` | `false` | Logs the raw replies once after start-up, as warnings, so you don't need to raise the log level. They contain no serial number |
| `capacity_scale` | `auto` | `auto` follows the firmware version. Set `0.1` or `1` if capacities are wrong by a factor of ten |

# Charge and discharge switches

They exist only if you add them:

```yaml
    charge_switch:
      name: "BATT1 Charge"
    discharge_switch:
      name: "BATT1 Discharge"
```

**Turning discharge off cuts the power to everything the battery feeds.** If the ESP32, your router or Home Assistant runs from that battery, you can then only turn it back on with the WattCycle app, next to the battery.

- Nothing is switched at start-up or after a reconnect. The state always comes from the battery, so `restore_mode` is refused.
- A command is ignored while the battery is not connected. It is never sent later.
- After a command, the switch changes only once the battery reports the new state. That takes up to about six seconds.
- While the battery is out of reach, a switch keeps showing its last state. `charge_mosfet` and `discharge_mosfet` turn unknown.

# Balancing settings

> **Experimental.** The write commands come from the WattCycle app. Nobody has published a real write to these two settings, and where the BMS keeps them is inferred. Until someone confirms both, treat every change as a test.

They exist only if you add them:

```yaml
    balance_start_voltage_number:
      name: "BATT1 Balance Start Voltage Setting"
    balance_start_diff_mv_number:
      name: "BATT1 Balance Start Difference Setting"
```

- Nothing is written at start-up or after a reconnect, only when you or an automation changes the value.
- A value outside the range that the battery reports is refused. So is any change before the battery's present settings have been read, or if its reply looks wrong.
- After a change, the settings are read back, and the number shows what the battery reports. If the battery kept another value, or a different setting changed as well, the log has a warning with the raw replies.
- The BMS probably keeps the value in flash memory, so don't change it from an automation that runs often.

First test:

1. Write down both values, as the app or the battery's display shows them.
2. Change the difference by 1 mV, and wait for `Battery confirms` in the log.
3. Check in the app or on the display that this value changed, and that nothing else did.
4. Change it back.

Turning balancing on or off and changing the balancing current are not included. The app has commands for both, but nobody has published their format or a way to read them back.

# What is confirmed

| Reading | Source |
|---|---|
| Live readings, `battery_mode`, MOSFET states | Read from a 48 V rack pack, and decoded correctly from recorded replies of other 4-cell and 16-cell packs, with firmware 0.x and 1.x |
| Charge and discharge switch commands | Match the ones recorded from the WattCycle app on a 12 V 314 Ah pack. Not tried on a 48 V pack |
| Voltage, current and temperature limits | Read from a 48 V rack pack, where the pack voltage limits match WattCycle's published ones, and decoded correctly from one 12 V 314 Ah pack |
| `discharge_current_limit_2` | Position inferred from the items around it |
| `balance_start_voltage`, `balance_start_diff_mv` | Position inferred. On that 12 V pack they read 3.40 V and 30 mV, which are WattCycle's stated balancing conditions for it. On the 48 V rack pack they read 3.45 V and 19 mV. Its display allows a difference of 5 to 50 mV, but nobody has checked yet that a change there shows up here |
| `balancing`, `balancing_cells`, `cells_balancing` | Layout from the app. Nobody has published a reply with a cell balancing, and the flags may not cover an active balancer. On that 12 V pack they stayed off, although its board warmed up as if it was balancing |
| `balance_current`, health and history | Layout from the app. No recorded reply contains them: every published one stops at SOC. The component asks once per connection with the newer request form and uses it if the battery answers |
| Protections and warnings | Layout from the app. A cell overvoltage has been seen on a real pack, the others not |
| Faults | Sources disagree on the order. This uses the order that a component for the TDT-1001 and the current app agree on |

A limit whose value or range makes no sense stays unknown, because the firmware then uses another layout.

# First test

1. Flash `demo-48v.yaml` or your own YAML with the entities you want. Leave the two switches out for now.
2. Compare voltage, current, SOC, cell voltages and the limits with the WattCycle app. Close the app again, or the ESP32 can't connect.
3. Add `diagnostics: true` under `- ble_client_id:`, flash, and copy every log line that starts with `Diagnostics:` and the numbered lines below it. They come within about half a minute after the connection.
4. Restart the ESP32 and copy them once more while the battery balances, near full charge.

These lines contain no serial number. The `Product serial` line does, so leave that one out when you share a log.

# Left out on purpose

- Changing protection limits or balancing settings, factory reset, restart, calibration and passwords. A wrong value there can damage the battery.
- Two time values in the health block (time until sleep, emergency time) and the heater, because their meaning is unclear.

# Development

`components/wattcycle_ble/wattcycle_protocol.cpp` holds the protocol and doesn't need ESPHome. Its tests run on a PC:

```sh
g++ -std=c++17 -Wall -Wextra -Icomponents/wattcycle_ble tests/test_protocol.cpp components/wattcycle_ble/wattcycle_protocol.cpp -o /tmp/test_protocol && /tmp/test_protocol
```

# Sources
Protocol notes and recorded replies come from these projects:
- [qume/wattcycle_ble](https://github.com/qume/wattcycle_ble)
- [patman15/aiobmsble](https://github.com/patman15/aiobmsble)
- [BreitiDE/ha_wattcycle_bms](https://github.com/BreitiDE/ha_wattcycle_bms)
- [crstophr/bluepowmon](https://github.com/crstophr/bluepowmon)
- [Hinoserm/esphome-tdt-bms](https://github.com/Hinoserm/esphome-tdt-bms), which reads the TDT-1001 over its RS232 port
- [StephenVivash/Common](https://github.com/StephenVivash/Common)

# esphome-wattcycle-ble
WattCycle BLE BMS implementation for ESPHome.

This is a fork of [frabnet/esphome-wattcycle-ble](https://github.com/frabnet/esphome-wattcycle-ble) by Frab, who wrote the component. It adds balancing, protections, configured limits, charge and discharge switches, and handling for more firmware versions. YAML written for the original keeps working.

Tested with (original): ESPHome 2026.4.3, ESP32 WT32-ETH01, WattCycle 12V 100Ah Deep Cycle Trolling Motor Battery.\
Tested with (this fork): ESPHome 2026.12.2, SMLIGHT SLZB-MR4U, WattCycle 48V 100Ah rack battery with a TDT 1001 BMS (firmware `1001_10016SW11L0829`). Live readings, status and limits come through. Balancing shows per cell, and the [active balancer settings](#active-balancer-settings) work, but this battery sends no balancing current. See [What is confirmed](#what-is-confirmed).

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
- `min_cell_v`, `max_cell_v` Lowest and highest cell voltage, in V
- `min_cell_number`, `max_cell_number` The cell that has it, counted from 1 like `cells_v`. If several cells are equal, it is the first of them
- `cells_v` List of individual cell voltages, in V
- `cell_temps` List of cell/probe temperatures, in °C

**Balancing**
- `balancing` On while any cell is balancing
- `balancing_cells` The cells that are balancing, like `1, 3`, or `none`
- `cells_balancing` List of on/off sensors, one per cell
- `balance_current` Balancing current, in A
- `balance_start_voltage` Cell voltage from which passive balancing may start, in V
- `balance_start_diff_mv` Cell difference from which passive balancing starts, in mV

**Active balancer settings** (these write to the battery, [read this first](#active-balancer-settings))
- `active_balance_start_diff` Cell difference from which the active balancer starts, 5 to 50 mV
- `active_balance_stop_voltage` Cell voltage below which the active balancer stops, 2.00 to 3.45 V
- `active_balance_current_limit` Current limit of the active balancer, 1.0 to 3.0 A
- `active_balance_mode` Active balancer `On` or `Off`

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

# How to use

## 1. Enable external component

```yaml
external_components:
  - source: github://LeStatV/esphome-wattcycle-ble
```

ESPHome keeps a downloaded copy for a day. If an option from this README is reported as invalid, add `refresh: 0s` below `source` for one build.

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
`demo.yaml` shows two 12 V batteries. `demo-48v.yaml` shows every reading for a 16-cell rack battery, and the settings of its active balancer.

## Options

| Option | Default | |
|---|---|---|
| `update_interval` | `10s` | How often live readings and status are read |
| `poll_offset` | `0s` | Extra delay before the first read, to stagger several batteries |
| `settings_interval` | `1h` | How often the configured limits are read. They are also read after each connection |
| `availability_timeout` | three updates, at least `60s` | Readings turn unknown after this long without a reply. `0s` keeps the last value, as the original did |
| `diagnostics` | `false` | Logs the raw replies after start-up, and later every setting that changes. They are logged as warnings, so you don't need to raise the log level. It only reads, and the replies contain no serial number |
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

# What is confirmed

| Reading | Source |
|---|---|
| Live readings, `battery_mode`, MOSFET states | Read from a 48 V rack pack, and decoded correctly from recorded replies of other 4-cell and 16-cell packs, with firmware 0.x and 1.x |
| Charge and discharge switch commands | Match the ones recorded from the WattCycle app on a 12 V 314 Ah pack. Not tried on a 48 V pack |
| Voltage, current and temperature limits | Read from a 48 V rack pack, where the pack voltage limits match WattCycle's published ones, and decoded correctly from one 12 V 314 Ah pack |
| `discharge_current_limit_2` | Position inferred from the items around it |
| `balance_start_voltage`, `balance_start_diff_mv` | On a 12 V pack they read 3.40 V and 30 mV, which are WattCycle's stated balancing conditions for it. On the 48 V rack pack they read 3.45 V and 19 mV, and the battery gives 19 mV as the lowest value too, like the app. That is not the setting of its [active balancer](#packs-with-an-active-balancer) |
| `balancing`, `balancing_cells`, `cells_balancing` | Layout from the app. On the 48 V rack pack, with its active balancer, two cells are on at a time, usually a high one and a low one, and they change every few seconds. On a 12 V pack they stayed off, although its board warmed up as if it was balancing |
| `balance_current`, health and history | Layout from the app. No recorded reply contains them: every published one stops at SOC, and so does the 48 V rack pack in both request forms. The component asks once per connection with the newer request form and uses it if the battery answers |
| Protections and warnings | Layout from the app. A cell overvoltage has been seen on a real pack, the others not |
| Faults | Sources disagree on the order. This uses the order that a component for the TDT-1001 and the current app agree on |

A limit whose value or range makes no sense stays unknown, because the firmware then uses another layout.

# Packs with an active balancer

Findings from one 48 V 100 Ah rack pack with a TDT-1001 BMS, firmware `1001_10016SW11L0829`:

- **Works over Bluetooth:** which cells are balancing.
- **Not found:** the balancing current and the state of health. The live reply has 60 bytes and ends at SOC, in both request forms. The app expects the balancing current further on in that same reply, so it can't show it for this battery either. The battery's own display does show the current.
- **A separate setting:** the display had "Opening Voltage Difference On" at 10 mV while `balance_start_diff_mv` read 19 mV. So `balance_start_diff_mv` doesn't show what the active balancer uses.
- **Not readable:** the app has write commands for the balancer's mode, start difference, stop voltage and current (registers 509 to 512). The battery refuses to read these four, and also 500, with error code 2. The app reads their present values from a longer register 50 reply. This battery's has 43 bytes and stops before them.
- **Not in the other settings either:** changing the difference and the current on the display changed none of the settings replies that this component knows (registers 1, 30, 50 and 70). The 3.0 A at the end of register 50 is therefore not the display's "Current Setting", although that also read 3.0 A before.
- **What the app does:** WattCycle's Android app 26.1.0 writes the start difference to register 510 and the stop voltage to 511, both as volts x 1000 in two bytes. It offers a page for the stop voltage only when the firmware starts with `1001` and the battery reports protocol version 4. This battery's replies carry version 0, and it still takes these commands.
- **Nothing around the live readings:** registers 142 to 145 and 147 to 149 are refused with error code 2, so they don't hold the balancing current either.

# Active balancer settings

These four change settings of the active balancer, and exist only if you add them, as `demo-48v.yaml` does:

```yaml
wattcycle_ble:
  - ble_client_id: wattcycle_ble_client_batt1
    active_balance_start_diff:
      name: "BATT1 Active Balancer Start Difference"
    active_balance_stop_voltage:
      name: "BATT1 Active Balancer Stop Voltage"
    active_balance_current_limit:
      name: "BATT1 Active Balancer Current Limit"
    active_balance_mode:
      name: "BATT1 Active Balancer"
```

They are not `balance_start_voltage` and `balance_start_diff_mv`. Those are the passive balancing settings, are only read, and don't change with these.

| Setting | Range | Status |
|---|---|---|
| `active_balance_start_diff` | 5 to 50 mV, as on the battery's display | A 48 V pack with firmware `1001_10016SW11L0829` accepted 12 mV, and its owner says that it works |
| `active_balance_stop_voltage` | 2.00 V, the factory value that an owner reported, to 3.45 V, the highest value that an owner of the same firmware is known to use | The owner of the same pack tried it and says that it works. The register and the format come from WattCycle's app |
| `active_balance_current_limit` | 1.0 to 3.0 A. 3 A is the balancer's rated current. The lower end is a cautious choice, not a known limit | The owner of the same pack tried it and says that it works. The app has the command, but its own presets never use it. The number format is the one that the battery uses for currents in its replies |
| `active_balance_mode` | `On` sends 0, `Off` sends 8, the only two values that the app uses | The owner of the same pack tried it and says that it works. The register and the values come from WattCycle's app |

- **The battery can't report these settings.** Each entity is unknown until the battery accepts a value from it, and then shows that last accepted value. It doesn't notice a change made on the display, and it is unknown again after the ESP32 restarts.
- `active_balance_mode` is a select and not a switch, because a switch can't be unknown and would show "off". `restore_mode` is refused.
- `active_balance_current_limit` is not `balance_current`, which is a reading and stays unknown on this firmware.
- While the active balancer is off, it does nothing to keep the cells even. Remember to turn it back on.
- A value is sent once, when you change it. Nothing is sent at start-up, after a reconnect, late or a second time. While the battery is not connected, a change is ignored.
- If the battery refuses a value, the entity keeps the earlier one. If it doesn't answer, or the connection drops before it does, the entity turns unknown, because the battery may have taken the value.
- The log shows the command, the raw answer and the result in lines that start with `Balancer setting:`.
- **An accepted stop voltage doesn't prove that the balancer uses it.** The display doesn't show this setting either, so only the balancer's behaviour can tell.
- A stop voltage above what your cells reach while charging would keep the active balancer off all the time.

## Check on/off and the current limit

The battery's display shows both, under PACK. Press **Refresh** there before each reading.

1. Note "Equalizing Switch" and "Current Setting".
2. Set `active_balance_mode` to `Off`. The display should show OFF.
3. Set it to `On`. The display should show ON.
4. Set `active_balance_current_limit` to 2.5 A, or to 2.0 A if it already was 2.5 A. The display should show that.
5. Set the current that you noted. The display should show it again, with the switch ON.

If something doesn't come back, set it on the display and press **Write**.

## Check the stop voltage

Do this while every cell is between about 3.20 and 3.40 V, for example while the battery discharges. Above 3.45 V no value in the range should stop the balancer, so a full battery can't show it.

1. Note the start difference on the display. Set `active_balance_start_diff` to 5 mV, and wait until `cell_spread_mv` stays above that.
2. Set `active_balance_stop_voltage` to 2.00 V. `balancing_cells` should list cells within a few minutes. If it stays at `none`, the check can't tell anything yet.
3. Set it to 3.45 V. If the setting works, `balancing_cells` goes to `none` and stays there for several minutes, while `cell_spread_mv` is still above 5 mV.
4. Set it to 2.00 V again. The cells should come back.
5. Set the two values that you want to keep.

One change can be a coincidence. Off at 3.45 V and on again at 2.00 V, twice in a row, is good evidence.

# First test

1. Flash `demo-48v.yaml` or your own YAML with the entities you want. Leave the two switches out for now.
2. Compare voltage, current, SOC, cell voltages and the limits with the WattCycle app. Close the app again, or the ESP32 can't connect.
3. Add `diagnostics: true` under `- ble_client_id:`, flash, and copy every log line that starts with `Diagnostics:` and the numbered lines below it. They come within about half a minute after the connection.
4. To find a setting that this component doesn't know yet, change it on the battery's display or in the app while the log runs. Within about half a minute, the reply that holds it is logged again as `changed`.

These lines contain no serial number. The `Product serial` line does, so leave that one out when you share a log.

# Left out on purpose

- Changing protection limits or passive balancing settings, factory reset, restart, calibration and passwords. A wrong value there can damage the battery.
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

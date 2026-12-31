import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import (
    binary_sensor,
    ble_client,
    number,
    select,
    sensor,
    switch,
    text_sensor,
)
from esphome.const import (
    CONF_ID,
    CONF_MODE,
    CONF_RESTORE_MODE,
    UNIT_VOLT,
    UNIT_AMPERE,
    UNIT_WATT,
    UNIT_CELSIUS,
    UNIT_PERCENT,
    DEVICE_CLASS_VOLTAGE,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_PROBLEM,
    ENTITY_CATEGORY_CONFIG,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_MINUTE,
)

DEPENDENCIES = ["ble_client"]
AUTO_LOAD = ["binary_sensor", "number", "select", "sensor", "switch", "text_sensor"]
MULTI_CONF = True

wattcycle_ble_ns = cg.esphome_ns.namespace("wattcycle_ble")
WattCycleBLE = wattcycle_ble_ns.class_(
    "WattCycleBLE",
    cg.Component,
    ble_client.BLEClientNode,
)
WattCycleSwitch = wattcycle_ble_ns.class_("WattCycleSwitch", switch.Switch)
WattCycleNumber = wattcycle_ble_ns.class_("WattCycleNumber", number.Number)
WattCycleSelect = wattcycle_ble_ns.class_("WattCycleSelect", select.Select)

CONF_WATTCYCLE_BLE_ID = "wattcycle_ble_id"
CONF_UPDATE_INTERVAL = "update_interval"
CONF_POLL_OFFSET = "poll_offset"
CONF_BATTERY_VOLTAGE = "battery_voltage"
CONF_BATTERY_CURRENT = "battery_current"
CONF_BATTERY_POWER = "battery_power"
CONF_MOS_TEMPERATURE = "mos_temperature"
CONF_PCB_TEMPERATURE = "pcb_temperature"
CONF_SOC = "soc"
CONF_REMAINING_CAPACITY = "remaining_ah"
CONF_TOTAL_CAPACITY = "total_ah"
CONF_DESIGN_CAPACITY = "design_ah"
CONF_CYCLES = "cycles"
CONF_CELL_VOLTAGES = "cells_v"
CONF_CELL_SPREAD = "cell_spread_mv"
CONF_MIN_CELL_VOLTAGE = "min_cell_v"
CONF_MAX_CELL_VOLTAGE = "max_cell_v"
CONF_MIN_CELL_NUMBER = "min_cell_number"
CONF_MAX_CELL_NUMBER = "max_cell_number"
CONF_CELL_TEMPERATURES = "cell_temps"
CONF_MODEL_OR_FW = "model_or_fw"
CONF_MANUFACTURER = "manufacturer"
CONF_SERIAL = "serial"
CONF_HARDWARE_VERSION = "hardware_version"
CONF_SETTINGS_INTERVAL = "settings_interval"
CONF_AVAILABILITY_TIMEOUT = "availability_timeout"
CONF_CAPACITY_SCALE = "capacity_scale"
CONF_DIAGNOSTICS = "diagnostics"
CONF_SOH = "soh"
CONF_CUMULATIVE_CAPACITY = "cumulative_ah"
CONF_REMAINING_TIME = "remaining_time"
CONF_PROTECTION_COUNT = "protection_count"
CONF_BALANCE_CURRENT = "balance_current"
CONF_CELLS_BALANCING = "cells_balancing"
CONF_CHARGE_SWITCH = "charge_switch"
CONF_DISCHARGE_SWITCH = "discharge_switch"
CONF_ACTIVE_BALANCE_MODE = "active_balance_mode"

NEVER_MS = 0xFFFFFFFF


def _limit_schema(unit, decimals, device_class=None):
    kwargs = {} if device_class is None else {"device_class": device_class}
    return sensor.sensor_schema(
        unit_of_measurement=unit,
        accuracy_decimals=decimals,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        **kwargs,
    )


# Limits configured in the BMS: YAML key -> (C++ id, schema)
LIMITS = {
    **{
        f"{key}_{kind}": (
            f"LIMIT_{key.upper()}{suffix}",
            _limit_schema(UNIT_VOLT, decimals, DEVICE_CLASS_VOLTAGE),
        )
        for key, decimals in (
            ("cell_overvoltage", 3),
            ("cell_undervoltage", 3),
            ("pack_overvoltage", 2),
            ("pack_undervoltage", 2),
        )
        for kind, suffix in (("limit", ""), ("recovery", "_RECOVERY"))
    },
    **{
        key: (cpp_id, _limit_schema(UNIT_AMPERE, 1, DEVICE_CLASS_CURRENT))
        for key, cpp_id in (
            ("charge_current_limit", "LIMIT_CHARGE_CURRENT"),
            ("discharge_current_limit", "LIMIT_DISCHARGE_CURRENT"),
            ("discharge_current_limit_2", "LIMIT_DISCHARGE_CURRENT_2"),
        )
    },
    **{
        f"{key}_{kind}": (
            f"LIMIT_{key.upper()}{suffix}",
            _limit_schema(UNIT_CELSIUS, 1, DEVICE_CLASS_TEMPERATURE),
        )
        for key in (
            "charge_high_temp",
            "charge_low_temp",
            "discharge_high_temp",
            "discharge_low_temp",
            "mos_high_temp",
        )
        for kind, suffix in (("limit", ""), ("recovery", "_RECOVERY"))
    },
    "balance_start_voltage": (
        "LIMIT_BALANCE_START_VOLTAGE",
        _limit_schema(UNIT_VOLT, 3, DEVICE_CLASS_VOLTAGE),
    ),
    "balance_start_diff_mv": ("LIMIT_BALANCE_START_DIFF", _limit_schema("mV", 0)),
    "sleep_timeout": (
        "LIMIT_SLEEP_TIMEOUT",
        _limit_schema(UNIT_MINUTE, 0, DEVICE_CLASS_DURATION),
    ),
}

# Status readings: YAML key -> schema
STATUS_TEXT_SENSORS = {
    "battery_mode": text_sensor.text_sensor_schema(),
    "protections": text_sensor.text_sensor_schema(),
    "warnings": text_sensor.text_sensor_schema(),
    "faults": text_sensor.text_sensor_schema(),
    "balancing_cells": text_sensor.text_sensor_schema(),
}
STATUS_BINARY_SENSORS = {
    "balancing": binary_sensor.binary_sensor_schema(),
    "problem": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PROBLEM),
    "warning": binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PROBLEM),
    "charge_mosfet": binary_sensor.binary_sensor_schema(),
    "discharge_mosfet": binary_sensor.binary_sensor_schema(),
}


def _reject_restore(config):
    # Restoring a state would switch the battery at every boot.
    if config.get(CONF_RESTORE_MODE, "DISABLED") != "DISABLED":
        raise cv.Invalid(
            "The battery keeps this state itself, so it can't be restored",
            path=[CONF_RESTORE_MODE],
        )
    for key in ("restore_state", "initial_state"):
        if key in config:
            raise cv.Invalid(
                "The battery keeps this state itself, so it can't be restored",
                path=[key],
            )
    return config


MOSFET_SWITCH_SCHEMA = cv.All(
    switch.switch_schema(
        WattCycleSwitch,
        block_inverted=True,
        default_restore_mode="DISABLED",
    ),
    _reject_restore,
)


def _active_balance_schema(unit, device_class=DEVICE_CLASS_VOLTAGE):
    return number.number_schema(
        WattCycleNumber,
        unit_of_measurement=unit,
        device_class=device_class,
        entity_category=ENTITY_CATEGORY_CONFIG,
    ).extend(
        {
            # A slider is too easy to move by accident.
            cv.Optional(CONF_MODE, default="BOX"): cv.enum(
                number.NUMBER_MODES, upper=True
            )
        }
    )


# Settings of the active balancer: YAML key -> (schema, range).
ACTIVE_BALANCE_SETTINGS = {
    # The range that the battery's own display offers.
    "active_balance_start_diff": (
        _active_balance_schema("mV"),
        {"min_value": 5, "max_value": 50, "step": 1},
    ),
    # From the factory value to the highest one that an owner is known to use.
    "active_balance_stop_voltage": (
        _active_balance_schema(UNIT_VOLT),
        {"min_value": 2.0, "max_value": 3.45, "step": 0.01},
    ),
    # Up to the rated current of the balancer.
    "active_balance_current_limit": (
        _active_balance_schema(UNIT_AMPERE, DEVICE_CLASS_CURRENT),
        {"min_value": 1.0, "max_value": 3.0, "step": 0.1},
    ),
}

CELL_VOLTAGE_SCHEMA = sensor.sensor_schema(
    unit_of_measurement=UNIT_VOLT,
    accuracy_decimals=3,
    device_class=DEVICE_CLASS_VOLTAGE,
    state_class=STATE_CLASS_MEASUREMENT,
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(WattCycleBLE),
        cv.Required(ble_client.CONF_BLE_CLIENT_ID): cv.use_id(ble_client.BLEClient),
        cv.Optional(CONF_UPDATE_INTERVAL, default="10s"): cv.update_interval,
        cv.Optional(CONF_POLL_OFFSET, default="0s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_BATTERY_VOLTAGE): sensor.sensor_schema(
            unit_of_measurement=UNIT_VOLT,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_VOLTAGE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_BATTERY_CURRENT): sensor.sensor_schema(
            unit_of_measurement=UNIT_AMPERE,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_CURRENT,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_BATTERY_POWER): sensor.sensor_schema(
            unit_of_measurement=UNIT_WATT,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_POWER,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_MOS_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_PCB_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_SOC): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_BATTERY,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_REMAINING_CAPACITY): sensor.sensor_schema(
            unit_of_measurement="Ah",
            accuracy_decimals=1,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_TOTAL_CAPACITY): sensor.sensor_schema(
            unit_of_measurement="Ah",
            accuracy_decimals=1,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_DESIGN_CAPACITY): sensor.sensor_schema(
            unit_of_measurement="Ah",
            accuracy_decimals=1,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_CYCLES): sensor.sensor_schema(
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_CELL_SPREAD): sensor.sensor_schema(
            unit_of_measurement="mV",
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_MIN_CELL_VOLTAGE): CELL_VOLTAGE_SCHEMA,
        cv.Optional(CONF_MAX_CELL_VOLTAGE): CELL_VOLTAGE_SCHEMA,
        # No state class, because an average cell number means nothing.
        cv.Optional(CONF_MIN_CELL_NUMBER): sensor.sensor_schema(accuracy_decimals=0),
        cv.Optional(CONF_MAX_CELL_NUMBER): sensor.sensor_schema(accuracy_decimals=0),
        cv.Optional(CONF_CELL_VOLTAGES): cv.ensure_list(CELL_VOLTAGE_SCHEMA),
        cv.Optional(CONF_CELL_TEMPERATURES): cv.ensure_list(
            sensor.sensor_schema(
                unit_of_measurement=UNIT_CELSIUS,
                accuracy_decimals=1,
                device_class=DEVICE_CLASS_TEMPERATURE,
                state_class=STATE_CLASS_MEASUREMENT,
            )
        ),
        cv.Optional(CONF_MODEL_OR_FW): text_sensor.text_sensor_schema(),
        cv.Optional(CONF_MANUFACTURER): text_sensor.text_sensor_schema(),
        cv.Optional(CONF_SERIAL): text_sensor.text_sensor_schema(),
        cv.Optional(CONF_HARDWARE_VERSION): text_sensor.text_sensor_schema(),
        cv.Optional(CONF_SETTINGS_INTERVAL, default="1h"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(seconds=10)),
        ),
        cv.Optional(CONF_AVAILABILITY_TIMEOUT): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_DIAGNOSTICS, default=False): cv.boolean,
        cv.Optional(CONF_CAPACITY_SCALE, default="auto"): cv.Any(
            cv.one_of("auto", lower=True), cv.one_of(0.1, 1.0, float=True)
        ),
        cv.Optional(CONF_SOH): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_CUMULATIVE_CAPACITY): sensor.sensor_schema(
            unit_of_measurement="Ah",
            accuracy_decimals=1,
            state_class=STATE_CLASS_TOTAL_INCREASING,
        ),
        cv.Optional(CONF_REMAINING_TIME): sensor.sensor_schema(
            unit_of_measurement=UNIT_MINUTE,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_DURATION,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_PROTECTION_COUNT): sensor.sensor_schema(
            accuracy_decimals=0,
            state_class=STATE_CLASS_TOTAL_INCREASING,
        ),
        cv.Optional(CONF_BALANCE_CURRENT): sensor.sensor_schema(
            unit_of_measurement=UNIT_AMPERE,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_CURRENT,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        **{cv.Optional(key): schema for key, (_, schema) in LIMITS.items()},
        **{cv.Optional(key): schema for key, schema in STATUS_TEXT_SENSORS.items()},
        **{cv.Optional(key): schema for key, schema in STATUS_BINARY_SENSORS.items()},
        cv.Optional(CONF_CELLS_BALANCING): cv.ensure_list(
            binary_sensor.binary_sensor_schema()
        ),
        cv.Optional(CONF_CHARGE_SWITCH): MOSFET_SWITCH_SCHEMA,
        cv.Optional(CONF_DISCHARGE_SWITCH): MOSFET_SWITCH_SCHEMA,
        **{
            cv.Optional(key): schema
            for key, (schema, _) in ACTIVE_BALANCE_SETTINGS.items()
        },
        # Not a switch, because a switch can't be unknown and would show "off".
        cv.Optional(CONF_ACTIVE_BALANCE_MODE): select.select_schema(
            WattCycleSelect,
            entity_category=ENTITY_CATEGORY_CONFIG,
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


def _availability_timeout(config):
    if CONF_AVAILABILITY_TIMEOUT in config:
        return config[CONF_AVAILABILITY_TIMEOUT].total_milliseconds
    interval = config[CONF_UPDATE_INTERVAL].total_milliseconds
    if interval == NEVER_MS:
        return 0
    # Three missed polls, but at least a minute, so that a short drop leaves no gap.
    return min(max(3 * interval, 60000), NEVER_MS - 1)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    parent = await cg.get_variable(config[ble_client.CONF_BLE_CLIENT_ID])
    cg.add(var.set_parent(parent))

    cg.add(var.set_update_interval(config[CONF_UPDATE_INTERVAL]))
    cg.add(var.set_poll_offset(config[CONF_POLL_OFFSET]))
    cg.add(var.set_settings_interval(config[CONF_SETTINGS_INTERVAL]))
    cg.add(var.set_availability_timeout(_availability_timeout(config)))
    if config[CONF_DIAGNOSTICS]:
        cg.add(var.set_diagnostics(True))
    if config[CONF_CAPACITY_SCALE] != "auto":
        cg.add(var.set_capacity_scale(config[CONF_CAPACITY_SCALE]))

    if CONF_BATTERY_VOLTAGE in config:
        sens = await sensor.new_sensor(config[CONF_BATTERY_VOLTAGE])
        cg.add(var.set_battery_voltage_sensor(sens))

    if CONF_BATTERY_CURRENT in config:
        sens = await sensor.new_sensor(config[CONF_BATTERY_CURRENT])
        cg.add(var.set_battery_current_sensor(sens))

    if CONF_BATTERY_POWER in config:
        sens = await sensor.new_sensor(config[CONF_BATTERY_POWER])
        cg.add(var.set_battery_power_sensor(sens))

    if CONF_MOS_TEMPERATURE in config:
        sens = await sensor.new_sensor(config[CONF_MOS_TEMPERATURE])
        cg.add(var.set_mos_temperature_sensor(sens))

    if CONF_PCB_TEMPERATURE in config:
        sens = await sensor.new_sensor(config[CONF_PCB_TEMPERATURE])
        cg.add(var.set_pcb_temperature_sensor(sens))

    if CONF_SOC in config:
        sens = await sensor.new_sensor(config[CONF_SOC])
        cg.add(var.set_soc_sensor(sens))

    if CONF_REMAINING_CAPACITY in config:
        sens = await sensor.new_sensor(config[CONF_REMAINING_CAPACITY])
        cg.add(var.set_remaining_capacity_sensor(sens))

    if CONF_TOTAL_CAPACITY in config:
        sens = await sensor.new_sensor(config[CONF_TOTAL_CAPACITY])
        cg.add(var.set_total_capacity_sensor(sens))

    if CONF_DESIGN_CAPACITY in config:
        sens = await sensor.new_sensor(config[CONF_DESIGN_CAPACITY])
        cg.add(var.set_design_capacity_sensor(sens))

    if CONF_CYCLES in config:
        sens = await sensor.new_sensor(config[CONF_CYCLES])
        cg.add(var.set_cycles_sensor(sens))

    if CONF_CELL_SPREAD in config:
        sens = await sensor.new_sensor(config[CONF_CELL_SPREAD])
        cg.add(var.set_cell_spread_sensor(sens))

    for key, setter in (
        (CONF_MIN_CELL_VOLTAGE, "set_min_cell_voltage_sensor"),
        (CONF_MAX_CELL_VOLTAGE, "set_max_cell_voltage_sensor"),
        (CONF_MIN_CELL_NUMBER, "set_min_cell_number_sensor"),
        (CONF_MAX_CELL_NUMBER, "set_max_cell_number_sensor"),
    ):
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(getattr(var, setter)(sens))

    for conf in config.get(CONF_CELL_VOLTAGES, []):
        sens = await sensor.new_sensor(conf)
        cg.add(var.add_cell_voltage_sensor(sens))

    for conf in config.get(CONF_CELL_TEMPERATURES, []):
        sens = await sensor.new_sensor(conf)
        cg.add(var.add_cell_temperature_sensor(sens))

    if CONF_MODEL_OR_FW in config:
        sens = await text_sensor.new_text_sensor(config[CONF_MODEL_OR_FW])
        cg.add(var.set_model_or_fw_text_sensor(sens))

    if CONF_MANUFACTURER in config:
        sens = await text_sensor.new_text_sensor(config[CONF_MANUFACTURER])
        cg.add(var.set_manufacturer_text_sensor(sens))

    if CONF_SERIAL in config:
        sens = await text_sensor.new_text_sensor(config[CONF_SERIAL])
        cg.add(var.set_serial_text_sensor(sens))

    if CONF_HARDWARE_VERSION in config:
        sens = await text_sensor.new_text_sensor(config[CONF_HARDWARE_VERSION])
        cg.add(var.set_hardware_version_text_sensor(sens))

    for key, setter in (
        (CONF_SOH, "set_soh_sensor"),
        (CONF_CUMULATIVE_CAPACITY, "set_cumulative_capacity_sensor"),
        (CONF_REMAINING_TIME, "set_remaining_time_sensor"),
        (CONF_PROTECTION_COUNT, "set_protection_count_sensor"),
        (CONF_BALANCE_CURRENT, "set_balance_current_sensor"),
    ):
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(getattr(var, setter)(sens))

    for key, (cpp_id, _) in LIMITS.items():
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(var.set_limit_sensor(getattr(wattcycle_ble_ns, cpp_id), sens))

    for key in STATUS_TEXT_SENSORS:
        if key in config:
            sens = await text_sensor.new_text_sensor(config[key])
            cg.add(getattr(var, f"set_{key}_text_sensor")(sens))

    for key in STATUS_BINARY_SENSORS:
        if key in config:
            sens = await binary_sensor.new_binary_sensor(config[key])
            cg.add(getattr(var, f"set_{key}_binary_sensor")(sens))

    for conf in config.get(CONF_CELLS_BALANCING, []):
        sens = await binary_sensor.new_binary_sensor(conf)
        cg.add(var.add_cell_balancing_binary_sensor(sens))

    for key in (CONF_CHARGE_SWITCH, CONF_DISCHARGE_SWITCH):
        if key in config:
            sw = await switch.new_switch(config[key])
            cg.add(getattr(var, f"set_{key}")(sw))

    for key, (_, limits) in ACTIVE_BALANCE_SETTINGS.items():
        if key in config:
            num = await number.new_number(config[key], **limits)
            cg.add(getattr(var, f"set_{key}")(num))

    if CONF_ACTIVE_BALANCE_MODE in config:
        # The order is used in WattCycleSelect.
        sel = await select.new_select(
            config[CONF_ACTIVE_BALANCE_MODE], options=["On", "Off"]
        )
        cg.add(var.set_active_balance_mode(sel))

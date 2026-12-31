#pragma once

#include "esphome/core/component.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/ble_client/ble_client.h"
#include "esphome/components/number/number.h"
#include "esphome/components/select/select.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/esp32_ble_tracker/esp32_ble_tracker.h"
#include "wattcycle_protocol.h"
#include <array>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace esphome {
namespace wattcycle_ble {

// BLE GATT UUIDs
static const char *SERVICE_UUID = "0000fff0-0000-1000-8000-00805f9b34fb";
static const char *WRITE_UUID   = "0000fff2-0000-1000-8000-00805f9b34fb";
static const char *NOTIFY_UUID  = "0000fff1-0000-1000-8000-00805f9b34fb";
static const char *AUTH_UUID    = "0000fffa-0000-1000-8000-00805f9b34fb";

class WattCycleBLE;

/// Charge or discharge MOSFET. The state always comes from the BMS: nothing is
/// restored or written at start-up.
class WattCycleSwitch : public switch_::Switch {
public:
	void set_parent(WattCycleBLE *parent, uint16_t reg) {
		this->parent_ = parent;
		this->reg_ = reg;
	}

protected:
	void write_state(bool state) override;

	WattCycleBLE *parent_{nullptr};
	uint16_t reg_{0};
};

/// A setting of the active balancer. The BMS can't report it, so its entity shows the last value
/// that the BMS accepted from here. The battery's display can change it without this knowing.
class BalancerSetting {
public:
	void set_parent(WattCycleBLE *parent, uint16_t reg) {
		this->parent_ = parent;
		this->reg_ = reg;
	}
	uint16_t get_register() const {
		return this->reg_;
	}
	/// The setting and a value that is sent, for the log.
	std::string describe(uint16_t raw) const;

	virtual void accepted(uint16_t raw) = 0;
	virtual void set_unknown() = 0;

protected:
	~BalancerSetting() = default;

	WattCycleBLE *parent_{nullptr};
	uint16_t reg_{0};
};

class WattCycleNumber : public number::Number, public BalancerSetting {
public:
	/// The shown value as it is sent, and back.
	uint16_t to_raw(float value) const;
	float from_raw(uint16_t raw) const;
	void accepted(uint16_t raw) override;
	void set_unknown() override;

protected:
	void control(float value) override;
};

/// The active balancer on or off. A select, because it can be unknown.
class WattCycleSelect : public select::Select, public BalancerSetting {
public:
	void accepted(uint16_t raw) override;
	void set_unknown() override;

protected:
	void control(size_t index) override;
};

class WattCycleBLE : public Component, public ble_client::BLEClientNode {
public:
	void setup() override;
	void loop() override;
	void dump_config() override;
	float get_setup_priority() const override {
		return setup_priority::DATA;
	}

	void gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
	                         esp_ble_gattc_cb_param_t *param) override;

	void set_parent(ble_client::BLEClient *parent) {
		this->parent_ = parent;
		parent->register_ble_node(this);
	}

	void set_update_interval(uint32_t interval) {
		this->update_interval_ = interval;
	}
	void set_poll_offset(uint32_t offset) {
		this->poll_offset_ = offset;
	}
	/// How often the configured limits are read again.
	void set_settings_interval(uint32_t interval) {
		this->settings_interval_ = interval;
	}
	/// Readings turn unknown after this long without a valid reply. 0 keeps the last value.
	void set_availability_timeout(uint32_t timeout) {
		this->availability_timeout_ = timeout;
	}
	/// Logs raw replies as warnings, so that any log level shows them: first all of them, then the
	/// settings whenever they change. It only reads.
	void set_diagnostics(bool diagnostics) {
		this->diagnostics_ = diagnostics;
	}
	/// 0 picks the scale from the firmware version.
	void set_capacity_scale(float scale) {
		this->capacity_scale_ = scale;
	}

	void set_battery_voltage_sensor(sensor::Sensor *sensor) {
		this->battery_voltage_sensor_ = sensor;
	}
	void set_battery_current_sensor(sensor::Sensor *sensor) {
		this->battery_current_sensor_ = sensor;
	}
	void set_battery_power_sensor(sensor::Sensor *sensor)   {
		this->battery_power_sensor_ = sensor;
	}
	void set_mos_temperature_sensor(sensor::Sensor *sensor) {
		this->mos_temperature_sensor_ = sensor;
	}
	void set_pcb_temperature_sensor(sensor::Sensor *sensor) {
		this->pcb_temperature_sensor_ = sensor;
	}
	void set_soc_sensor(sensor::Sensor *sensor) {
		this->soc_sensor_ = sensor;
	}
	void set_remaining_capacity_sensor(sensor::Sensor *sensor) {
		this->remaining_capacity_sensor_ = sensor;
	}
	void set_total_capacity_sensor(sensor::Sensor *sensor) {
		this->total_capacity_sensor_ = sensor;
	}
	void set_design_capacity_sensor(sensor::Sensor *sensor) {
		this->design_capacity_sensor_ = sensor;
	}
	void set_cycles_sensor(sensor::Sensor *sensor) {
		this->cycles_sensor_ = sensor;
	}
	void set_cell_spread_sensor(sensor::Sensor *sensor) {
		this->cell_spread_sensor_ = sensor;
	}
	void set_min_cell_voltage_sensor(sensor::Sensor *sensor) {
		this->min_cell_voltage_sensor_ = sensor;
	}
	void set_max_cell_voltage_sensor(sensor::Sensor *sensor) {
		this->max_cell_voltage_sensor_ = sensor;
	}
	void set_min_cell_number_sensor(sensor::Sensor *sensor) {
		this->min_cell_number_sensor_ = sensor;
	}
	void set_max_cell_number_sensor(sensor::Sensor *sensor) {
		this->max_cell_number_sensor_ = sensor;
	}
	void add_cell_voltage_sensor(sensor::Sensor *sensor) {
		this->cell_voltage_sensors_.push_back(sensor);
	}
	void add_cell_temperature_sensor(sensor::Sensor *sensor) {
		this->cell_temperature_sensors_.push_back(sensor);
	}
	void set_model_or_fw_text_sensor(text_sensor::TextSensor *sensor) {
		this->model_or_fw_text_sensor_ = sensor;
	}
	void set_manufacturer_text_sensor(text_sensor::TextSensor *sensor) {
		this->manufacturer_text_sensor_ = sensor;
	}
	void set_serial_text_sensor(text_sensor::TextSensor *sensor) {
		this->serial_text_sensor_ = sensor;
	}
	void set_hardware_version_text_sensor(text_sensor::TextSensor *sensor) {
		this->hardware_version_text_sensor_ = sensor;
	}

	void set_soh_sensor(sensor::Sensor *sensor) {
		this->soh_sensor_ = sensor;
	}
	void set_cumulative_capacity_sensor(sensor::Sensor *sensor) {
		this->cumulative_capacity_sensor_ = sensor;
	}
	void set_remaining_time_sensor(sensor::Sensor *sensor) {
		this->remaining_time_sensor_ = sensor;
	}
	void set_protection_count_sensor(sensor::Sensor *sensor) {
		this->protection_count_sensor_ = sensor;
	}
	void set_balance_current_sensor(sensor::Sensor *sensor) {
		this->balance_current_sensor_ = sensor;
	}
	void set_limit_sensor(LimitId id, sensor::Sensor *sensor) {
		this->limit_sensors_[id] = sensor;
	}

	void set_battery_mode_text_sensor(text_sensor::TextSensor *sensor) {
		this->battery_mode_text_sensor_ = sensor;
	}
	void set_protections_text_sensor(text_sensor::TextSensor *sensor) {
		this->protections_text_sensor_ = sensor;
	}
	void set_warnings_text_sensor(text_sensor::TextSensor *sensor) {
		this->warnings_text_sensor_ = sensor;
	}
	void set_faults_text_sensor(text_sensor::TextSensor *sensor) {
		this->faults_text_sensor_ = sensor;
	}
	void set_balancing_cells_text_sensor(text_sensor::TextSensor *sensor) {
		this->balancing_cells_text_sensor_ = sensor;
	}

	void set_balancing_binary_sensor(binary_sensor::BinarySensor *sensor) {
		this->balancing_binary_sensor_ = sensor;
	}
	void add_cell_balancing_binary_sensor(binary_sensor::BinarySensor *sensor) {
		this->cell_balancing_binary_sensors_.push_back(sensor);
	}
	void set_problem_binary_sensor(binary_sensor::BinarySensor *sensor) {
		this->problem_binary_sensor_ = sensor;
	}
	void set_warning_binary_sensor(binary_sensor::BinarySensor *sensor) {
		this->warning_binary_sensor_ = sensor;
	}
	void set_charge_mosfet_binary_sensor(binary_sensor::BinarySensor *sensor) {
		this->charge_mosfet_binary_sensor_ = sensor;
	}
	void set_discharge_mosfet_binary_sensor(binary_sensor::BinarySensor *sensor) {
		this->discharge_mosfet_binary_sensor_ = sensor;
	}

	void set_charge_switch(WattCycleSwitch *sw) {
		sw->set_parent(this, REG_CHARGE_SWITCH);
		this->switches_[0].entity = sw;
	}
	void set_discharge_switch(WattCycleSwitch *sw) {
		sw->set_parent(this, REG_DISCHARGE_SWITCH);
		this->switches_[1].entity = sw;
	}

	void set_active_balance_start_diff(WattCycleNumber *number) {
		number->set_parent(this, REG_ACTIVE_BALANCE_START_DIFF);
	}
	void set_active_balance_stop_voltage(WattCycleNumber *number) {
		number->set_parent(this, REG_ACTIVE_BALANCE_STOP_VOLTAGE);
	}
	void set_active_balance_current_limit(WattCycleNumber *number) {
		number->set_parent(this, REG_ACTIVE_BALANCE_CURRENT);
	}
	void set_active_balance_mode(WattCycleSelect *select) {
		select->set_parent(this, REG_ACTIVE_BALANCE_MODE);
	}

	/// Used by WattCycleSwitch.
	void request_switch(uint16_t reg, bool state);
	/// Used by the balancer settings. Sends one write, and never sends it again by itself.
	void request_setting(BalancerSetting *setting, uint16_t raw);

protected:
	// Non-blocking delays used after GATT operations.
	bool auth_pending_{false};
	uint32_t auth_pending_since_{0};
	bool post_auth_pending_{false};
	uint32_t post_auth_pending_since_{0};


	// Sensors
	sensor::Sensor *battery_voltage_sensor_{nullptr};
	sensor::Sensor *battery_current_sensor_{nullptr};
	sensor::Sensor *battery_power_sensor_{nullptr};
	sensor::Sensor *mos_temperature_sensor_{nullptr};
	sensor::Sensor *pcb_temperature_sensor_{nullptr};
	sensor::Sensor *soc_sensor_{nullptr};
	sensor::Sensor *remaining_capacity_sensor_{nullptr};
	sensor::Sensor *total_capacity_sensor_{nullptr};
	sensor::Sensor *design_capacity_sensor_{nullptr};
	sensor::Sensor *cycles_sensor_{nullptr};
	sensor::Sensor *cell_spread_sensor_{nullptr};
	sensor::Sensor *min_cell_voltage_sensor_{nullptr};
	sensor::Sensor *max_cell_voltage_sensor_{nullptr};
	sensor::Sensor *min_cell_number_sensor_{nullptr};
	sensor::Sensor *max_cell_number_sensor_{nullptr};
	std::vector<sensor::Sensor *> cell_voltage_sensors_;
	std::vector<sensor::Sensor *> cell_temperature_sensors_;
	text_sensor::TextSensor *model_or_fw_text_sensor_{nullptr};
	text_sensor::TextSensor *manufacturer_text_sensor_{nullptr};
	text_sensor::TextSensor *serial_text_sensor_{nullptr};
	text_sensor::TextSensor *hardware_version_text_sensor_{nullptr};
	sensor::Sensor *soh_sensor_{nullptr};
	sensor::Sensor *cumulative_capacity_sensor_{nullptr};
	sensor::Sensor *remaining_time_sensor_{nullptr};
	sensor::Sensor *protection_count_sensor_{nullptr};
	sensor::Sensor *balance_current_sensor_{nullptr};
	std::array<sensor::Sensor *, LIMIT_COUNT> limit_sensors_{};
	text_sensor::TextSensor *battery_mode_text_sensor_{nullptr};
	text_sensor::TextSensor *protections_text_sensor_{nullptr};
	text_sensor::TextSensor *warnings_text_sensor_{nullptr};
	text_sensor::TextSensor *faults_text_sensor_{nullptr};
	text_sensor::TextSensor *balancing_cells_text_sensor_{nullptr};
	binary_sensor::BinarySensor *balancing_binary_sensor_{nullptr};
	std::vector<binary_sensor::BinarySensor *> cell_balancing_binary_sensors_;
	binary_sensor::BinarySensor *problem_binary_sensor_{nullptr};
	binary_sensor::BinarySensor *warning_binary_sensor_{nullptr};
	binary_sensor::BinarySensor *charge_mosfet_binary_sensor_{nullptr};
	binary_sensor::BinarySensor *discharge_mosfet_binary_sensor_{nullptr};

	// Timing
	uint32_t update_interval_{10000};
	uint32_t poll_offset_{0};
	uint32_t last_poll_{0};
	uint32_t settings_interval_{3600000};
	uint32_t last_settings_{0};
	uint32_t availability_timeout_{0};
	uint32_t last_analog_{0};
	uint32_t last_status_{0};
	bool poll_due_{false};
	bool settings_due_{true};
	bool analog_live_{false};
	bool status_live_{false};

	// Connection state
	bool authenticated_{false};
	bool auth_sent_{false};
	bool product_read_{false};

	// Handle GATT
	uint16_t notify_handle_{0};
	uint16_t write_handle_{0};

	uint16_t auth_handle_{0};

	// One request is sent at a time, and the next one waits for its reply or timeout.
	struct Request {
		uint16_t reg;
		bool write{false};
		bool value{false};
		bool extended{false};
		bool diagnostic{false};
		BalancerSetting *setting{nullptr};  // set for a write to a balancer setting
		uint16_t raw{0};                    // the value for it
		uint32_t queued{0};                 // when it was asked for
		uint8_t attempts{0};
	};
	std::deque<Request> queue_;
	std::optional<Request> active_;
	uint32_t request_time_{0};
	uint8_t failed_polls_{0};
	bool diagnostics_{false};
	bool diagnostics_started_{false};
	uint32_t diagnostics_time_{0};
	std::deque<Request> diagnostics_queue_;                      // survives a reconnect
	std::map<uint16_t, std::vector<uint8_t>> diagnostics_seen_;  // settings the battery answered
	uint8_t product_tries_{0};

	// Learned from the battery, and kept across reconnects.
	uint8_t head_{HEAD_ALT};
	bool head_confirmed_{false};
	enum class Extension : uint8_t { UNTESTED, AVAILABLE, MISSING } extension_{Extension::UNTESTED};
	float capacity_scale_{0};
	float detected_capacity_scale_{0.1f};
	size_t cell_count_{0};

	struct SwitchState {
		WattCycleSwitch *entity{nullptr};
		bool pending{false};
		bool target{false};
		uint32_t deadline{0};
	};
	std::array<SwitchState, 2> switches_;
	uint32_t switch_check_time_{0};

	FrameAssembler assembler_;

	// Internal helpers
	void authenticate_();
	void reset_connection_();
	void start_poll_(uint32_t now);
	void queue_diagnostics_(uint32_t now);
	void log_diagnostics_(const Frame &frame);
	void send_request_(uint32_t now);
	void handle_timeout_();
	void finish_request_();
	void fail_request_(const char *reason);
	void handle_frame_(const Frame &frame);
	void handle_analog_(const Frame &frame);
	void handle_status_(const Frame &frame);
	void handle_product_(const Frame &frame);
	void handle_limits_(const std::vector<LimitValue> &limits);
	void check_availability_(uint32_t now);
	void clear_analog_();
	void clear_status_();
	void start_switch_check_(uint16_t reg);
	void finish_setting_(bool accepted, const char *result);
	void forget_settings_();
	void drop_unconfirmed_(uint32_t now);
	bool wants_status_() const;
	bool wants_extension_() const;
	bool wants_limits_(LimitId first, LimitId last) const;
	bool switch_pending_() const;
};

}  // namespace wattcycle_ble
}  // namespace esphome

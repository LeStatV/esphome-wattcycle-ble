#include "wattcycle_ble.h"
#include "esphome/core/controller_registry.h"
#include "esphome/core/defines.h"
#include "esphome/core/log.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>

namespace espbt = esphome::esp32_ble_tracker;

namespace esphome {
namespace wattcycle_ble {

static const char *const TAG = "wattcycle_ble";

static const uint32_t REQUEST_TIMEOUT = 2000;
static const uint32_t REQUEST_GAP = 50;
static const uint8_t REQUEST_ATTEMPTS = 2;
static const uint8_t MAX_FAILED_POLLS = 3;
static const uint8_t MAX_PRODUCT_TRIES = 2;  // per connection
static const uint32_t SWITCH_CHECK_INTERVAL = 500;
static const uint32_t SWITCH_TIMEOUT = 6000;
static const uint32_t CONFIRM_GRACE = 5000;
static const uint32_t DIAGNOSTICS_INTERVAL = 30000;
static const uint32_t SETTING_TIMEOUT = 5000;
static const uint32_t SETTING_MAX_WAIT = 8000;
static const uint32_t NEVER = UINT32_MAX;

static void publish(sensor::Sensor *sensor, float value) {
	if (sensor != nullptr) {
		sensor->publish_state(value);
	}
}

/// For values that some firmware doesn't send: those stay unknown.
template<typename T> static void publish(sensor::Sensor *sensor, const std::optional<T> &value) {
	if (sensor != nullptr && value.has_value()) {
		sensor->publish_state(*value);
	}
}

static void publish(text_sensor::TextSensor *sensor, const std::string &value) {
	if (sensor != nullptr) {
		sensor->publish_state(value);
	}
}

static void publish(binary_sensor::BinarySensor *sensor, bool value) {
	if (sensor != nullptr) {
		sensor->publish_state(value);
	}
}

static void invalidate(sensor::Sensor *sensor) {
	if (sensor != nullptr && sensor->has_state()) {
		sensor->publish_state(NAN);
	}
}

static void invalidate(text_sensor::TextSensor *sensor) {
	if (sensor != nullptr && sensor->has_state()) {
		sensor->publish_state("unknown");
	}
}

static void invalidate(binary_sensor::BinarySensor *sensor) {
	if (sensor != nullptr) {
		sensor->invalidate_state();
	}
}

void WattCycleSwitch::write_state(bool state) {
	this->parent_->request_switch(this->reg_, state);
}

std::string BalancerSetting::describe(uint16_t raw) const {
	char text[40];
	switch (this->reg_) {
	case REG_ACTIVE_BALANCE_MODE:
		return raw == ACTIVE_BALANCE_ON ? "mode to on" : "mode to off";
	case REG_ACTIVE_BALANCE_CURRENT:
		snprintf(text, sizeof(text), "current limit to %.1f A", decode_current(raw));
		return text;
	default:
		snprintf(text, sizeof(text), "%s to %u mV",
		         this->reg_ == REG_ACTIVE_BALANCE_START_DIFF ? "start difference" : "stop voltage", unsigned(raw));
		return text;
	}
}

// The entities publish a value only once the BMS accepts it.
void WattCycleNumber::control(float value) {
	this->parent_->request_setting(this, this->to_raw(value));
}

uint16_t WattCycleNumber::to_raw(float value) const {
	switch (this->reg_) {
	case REG_ACTIVE_BALANCE_CURRENT:
		return encode_current(value);
	case REG_ACTIVE_BALANCE_STOP_VOLTAGE:
		return uint16_t(std::lround(value * 1000));
	default:
		return uint16_t(std::lround(value));
	}
}

float WattCycleNumber::from_raw(uint16_t raw) const {
	switch (this->reg_) {
	case REG_ACTIVE_BALANCE_CURRENT:
		return decode_current(raw);
	case REG_ACTIVE_BALANCE_STOP_VOLTAGE:
		return raw / 1000.0f;
	default:
		return raw;
	}
}

void WattCycleNumber::accepted(uint16_t raw) {
	this->publish_state(this->from_raw(raw));
}

void WattCycleNumber::set_unknown() {
	if (this->has_state() && !std::isnan(this->state)) {
		this->publish_state(NAN);
	}
}

void WattCycleSelect::control(size_t index) {
	this->parent_->request_setting(this, index == 0 ? ACTIVE_BALANCE_ON : ACTIVE_BALANCE_OFF);
}

void WattCycleSelect::accepted(uint16_t raw) {
	this->publish_state(size_t(raw == ACTIVE_BALANCE_ON ? 0 : 1));
}

void WattCycleSelect::set_unknown() {
	if (!this->has_state()) {
		return;
	}
	this->set_has_state(false);
#if defined(USE_SELECT) && defined(USE_CONTROLLER_REGISTRY)
	ControllerRegistry::notify_select_update(this);
#endif
}

void WattCycleBLE::setup() {
	ESP_LOGCONFIG(TAG, "Setting up WattCycle BLE...");
}

void WattCycleBLE::dump_config() {
	ESP_LOGCONFIG(TAG, "WattCycle BLE:");
	ESP_LOGCONFIG(TAG, "  Update interval: %" PRIu32 "s", this->update_interval_ / 1000);
	ESP_LOGCONFIG(TAG, "  Poll offset: %" PRIu32 "ms", this->poll_offset_);
	ESP_LOGCONFIG(TAG, "  Settings interval: %" PRIu32 "s", this->settings_interval_ / 1000);
	ESP_LOGCONFIG(TAG, "  Availability timeout: %" PRIu32 "s", this->availability_timeout_ / 1000);
	LOG_SENSOR("  ", "Battery Voltage", this->battery_voltage_sensor_);
	LOG_SENSOR("  ", "Battery Current", this->battery_current_sensor_);
	LOG_SENSOR("  ", "Battery Power", this->battery_power_sensor_);
	LOG_SENSOR("  ", "MOS Temperature", this->mos_temperature_sensor_);
	LOG_SENSOR("  ", "PCB Temperature", this->pcb_temperature_sensor_);
	LOG_SENSOR("  ", "SOC", this->soc_sensor_);
	LOG_SENSOR("  ", "Remaining Capacity", this->remaining_capacity_sensor_);
	LOG_SENSOR("  ", "Total Capacity", this->total_capacity_sensor_);
	LOG_SENSOR("  ", "Design Capacity", this->design_capacity_sensor_);
	LOG_SENSOR("  ", "Cycles", this->cycles_sensor_);
	LOG_SENSOR("  ", "Cell Spread", this->cell_spread_sensor_);
	LOG_SENSOR("  ", "Lowest Cell Voltage", this->min_cell_voltage_sensor_);
	LOG_SENSOR("  ", "Highest Cell Voltage", this->max_cell_voltage_sensor_);
	LOG_SENSOR("  ", "Lowest Cell Number", this->min_cell_number_sensor_);
	LOG_SENSOR("  ", "Highest Cell Number", this->max_cell_number_sensor_);
	ESP_LOGCONFIG(TAG, "  Cell voltage sensors: %zu", this->cell_voltage_sensors_.size());
	ESP_LOGCONFIG(TAG, "  Cell temperature sensors: %zu", this->cell_temperature_sensors_.size());
	LOG_TEXT_SENSOR("  ", "Model/Firmware", this->model_or_fw_text_sensor_);
	LOG_TEXT_SENSOR("  ", "Manufacturer", this->manufacturer_text_sensor_);
	LOG_TEXT_SENSOR("  ", "Serial", this->serial_text_sensor_);
	LOG_TEXT_SENSOR("  ", "Hardware Version", this->hardware_version_text_sensor_);
	LOG_SENSOR("  ", "State of Health", this->soh_sensor_);
	LOG_SENSOR("  ", "Cumulative Capacity", this->cumulative_capacity_sensor_);
	LOG_SENSOR("  ", "Remaining Time", this->remaining_time_sensor_);
	LOG_SENSOR("  ", "Protection Count", this->protection_count_sensor_);
	LOG_SENSOR("  ", "Balance Current", this->balance_current_sensor_);
	for (auto *sensor : this->limit_sensors_) {
		LOG_SENSOR("  ", "Limit", sensor);
	}
	LOG_TEXT_SENSOR("  ", "Battery Mode", this->battery_mode_text_sensor_);
	LOG_TEXT_SENSOR("  ", "Protections", this->protections_text_sensor_);
	LOG_TEXT_SENSOR("  ", "Warnings", this->warnings_text_sensor_);
	LOG_TEXT_SENSOR("  ", "Faults", this->faults_text_sensor_);
	LOG_TEXT_SENSOR("  ", "Balancing Cells", this->balancing_cells_text_sensor_);
	LOG_BINARY_SENSOR("  ", "Balancing", this->balancing_binary_sensor_);
	ESP_LOGCONFIG(TAG, "  Cell balancing sensors: %zu", this->cell_balancing_binary_sensors_.size());
	LOG_BINARY_SENSOR("  ", "Problem", this->problem_binary_sensor_);
	LOG_BINARY_SENSOR("  ", "Warning", this->warning_binary_sensor_);
	LOG_BINARY_SENSOR("  ", "Charge MOSFET", this->charge_mosfet_binary_sensor_);
	LOG_BINARY_SENSOR("  ", "Discharge MOSFET", this->discharge_mosfet_binary_sensor_);
	LOG_SWITCH("  ", "Charge Switch", this->switches_[0].entity);
	LOG_SWITCH("  ", "Discharge Switch", this->switches_[1].entity);
}

void WattCycleBLE::loop() {
	this->check_availability_(millis());

	// Wait briefly after CCCD setup before writing the auth key.
	if (this->auth_pending_) {
		if (millis() - this->auth_pending_since_ >= 200) {
			this->auth_pending_ = false;
			this->authenticate_();
		}
		return;
	}

	// Match the reference flow: after "HiLink", give the BMS time before the first read.
	if (this->post_auth_pending_) {
		// On first connection use the full offset to stagger two BMS instances.
		// On reconnects the two clients reconnect at naturally different times,
		// so a shorter fixed delay (150ms) is enough.
		uint32_t post_auth_delay = this->product_read_
		    ? 150
		    : 300 + this->poll_offset_;
		if (millis() - this->post_auth_pending_since_ >= post_auth_delay) {
			this->post_auth_pending_ = false;
			this->poll_due_ = true;
		}
		return;
	}

	// Wait until the BLE client is authenticated and connected.
	if (!this->authenticated_ || this->node_state != espbt::ClientState::ESTABLISHED) {
		return;
	}

	uint32_t now = millis();
	if (this->active_.has_value()) {
		if (now - this->request_time_ >= (this->active_->setting != nullptr ? SETTING_TIMEOUT : REQUEST_TIMEOUT)) {
			this->handle_timeout_();
		}
		return;
	}

	this->drop_unconfirmed_(now);

	// After a switch command, read the status until the MOSFET follows.
	if (this->switch_pending_() && this->queue_.empty() && now - this->switch_check_time_ >= SWITCH_CHECK_INTERVAL) {
		this->switch_check_time_ = now;
		this->queue_.push_back({REG_STATUS});
	}

	bool interval_passed = this->update_interval_ != NEVER && now - this->last_poll_ >= this->update_interval_;
	if (this->queue_.empty() && (this->poll_due_ || interval_passed)) {
		this->start_poll_(now);
	}
	if (this->diagnostics_ && this->analog_live_ && this->queue_.empty()) {
		this->queue_diagnostics_(now);
	}

	if (!this->queue_.empty() && now - this->request_time_ >= REQUEST_GAP) {
		this->send_request_(now);
	}
}

void WattCycleBLE::start_poll_(uint32_t now) {
	this->poll_due_ = false;
	this->last_poll_ = now;

	// The product reply holds the firmware version, which decides how capacities are read.
	if (!this->product_read_ && this->product_tries_ < MAX_PRODUCT_TRIES) {
		this->product_tries_++;
		this->queue_.push_back({REG_PRODUCT});
	}
	Request analog{REG_ANALOG};
	analog.extended = this->extension_ == Extension::AVAILABLE;
	this->queue_.push_back(analog);
	if (this->wants_status_()) {
		this->queue_.push_back({REG_STATUS});
	}

	if (this->settings_due_ || now - this->last_settings_ >= this->settings_interval_) {
		this->settings_due_ = false;
		this->last_settings_ = now;
		if (this->wants_limits_(LIMIT_CHARGE_HIGH_TEMP, LIMIT_MOS_HIGH_TEMP_RECOVERY)) {
			this->queue_.push_back({REG_TEMP_LIMITS});
		}
		if (this->wants_limits_(LIMIT_BALANCE_START_VOLTAGE, LIMIT_SLEEP_TIMEOUT)) {
			this->queue_.push_back({REG_CELL_SETTINGS});
		}
		if (this->wants_limits_(LIMIT_CELL_OVERVOLTAGE, LIMIT_DISCHARGE_CURRENT_2)) {
			this->queue_.push_back({REG_PROTECTION_LIMITS});
		}
	}
}

void WattCycleBLE::queue_diagnostics_(uint32_t now) {
	auto add = [this](uint16_t reg, bool extended) {
		Request request{reg};
		request.extended = extended;
		request.diagnostic = true;
		this->diagnostics_queue_.push_back(request);
	};
	if (!this->diagnostics_started_) {
		this->diagnostics_started_ = true;
		this->diagnostics_time_ = now;
		ESP_LOGW(TAG, "Diagnostics: raw replies follow. Later only settings that change");
		for (uint16_t reg : {REG_CONNECTION, REG_CELL_SETTINGS, REG_PROTECTION_LIMITS, REG_TEMP_LIMITS, REG_ANALOG,
		                     REG_STATUS
		                    }) {
			add(reg, false);
		}
		for (uint16_t reg : {REG_CELL_SETTINGS, REG_ANALOG, REG_STATUS}) {
			add(reg, true);
		}
		// Last, because nobody knows how a battery takes these.
		for (uint16_t reg : {REG_SYSTEM_SETTINGS, REG_ACTIVE_BALANCE_MODE, REG_ACTIVE_BALANCE_START_DIFF,
		                     REG_ACTIVE_BALANCE_STOP_VOLTAGE, REG_ACTIVE_BALANCE_CURRENT
		                    }) {
			add(reg, false);
		}
	} else if (this->diagnostics_queue_.empty() && now - this->diagnostics_time_ >= DIAGNOSTICS_INTERVAL) {
		this->diagnostics_time_ = now;
		for (const auto &item : this->diagnostics_seen_) {
			add(item.first, false);
		}
	}
	if (!this->diagnostics_queue_.empty()) {
		this->queue_.push_back(this->diagnostics_queue_.front());
		this->diagnostics_queue_.pop_front();
	}
}

void WattCycleBLE::log_diagnostics_(const Frame &frame) {
	const bool extended = this->active_->extended;
	const char *note = "";
	if (!extended && !frame.is_error() && !frame.payload.empty() && frame.reg != REG_ANALOG && frame.reg != REG_STATUS) {
		auto seen = this->diagnostics_seen_.find(frame.reg);
		if (seen != this->diagnostics_seen_.end()) {
			if (seen->second == frame.payload) {
				return;
			}
			note = " changed,";
		}
		this->diagnostics_seen_[frame.reg] = frame.payload;
	} else if (this->diagnostics_seen_.count(frame.reg) != 0 && !extended) {
		return;  // refused this time
	}
	std::vector<uint8_t> payload = frame.payload;
	const bool hidden = hide_text(payload);
	ESP_LOGW(TAG, "Diagnostics: register 0x%04X%s %s, function 0x%02X version %u, %zu bytes%s", frame.reg, note,
	         extended ? "newer form" : "older form", frame.function, frame.version, payload.size(),
	         hidden ? ", text left out" : "");
	// Short lines, because the logger cuts long ones.
	for (size_t pos = 0; pos < payload.size(); pos += 32) {
		size_t size = std::min<size_t>(32, payload.size() - pos);
		ESP_LOGW(TAG, "  %3zu: %s", pos, to_hex(payload.data() + pos, size).c_str());
	}
}

void WattCycleBLE::reset_connection_() {
	// product_read_ and head_ are NOT reset here: they describe the battery, so
	// they stay valid across reconnects.
	if (this->extension_ == Extension::MISSING) {
		this->extension_ = Extension::UNTESTED;  // the test may have failed because of a bad link
	}
	this->product_tries_ = 0;
	this->authenticated_ = false;
	this->auth_sent_ = false;
	this->auth_pending_ = false;
	this->post_auth_pending_ = false;
	this->poll_due_ = false;
	this->settings_due_ = true;
	this->failed_polls_ = 0;
	this->forget_settings_();
	this->active_.reset();
	this->assembler_.reset();
	// A command must never be sent late, after a reconnect.
	this->queue_.clear();
	for (auto &item : this->switches_) {
		item.pending = false;
	}
}

void WattCycleBLE::gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                                       esp_ble_gattc_cb_param_t *param) {
	switch (event) {
	case ESP_GATTC_OPEN_EVT:
		if (param->open.status == ESP_GATT_OK) {
			ESP_LOGI(TAG, "Connected to WattCycle BMS");
			this->reset_connection_();
		}
		break;

	case ESP_GATTC_DISCONNECT_EVT:
		ESP_LOGW(TAG, "Disconnected from WattCycle BMS");
		this->reset_connection_();
		this->notify_handle_ = 0;
		this->write_handle_ = 0;
		this->auth_handle_ = 0;
		break;

	case ESP_GATTC_SEARCH_CMPL_EVT: {
		auto *service = this->parent_->get_service(espbt::ESPBTUUID::from_raw(SERVICE_UUID));
		if (service == nullptr) {
			ESP_LOGE(TAG, "Service not found");
			break;
		}

		auto *write_char = service->get_characteristic(espbt::ESPBTUUID::from_raw(WRITE_UUID));
		if (write_char == nullptr) {
			ESP_LOGE(TAG, "Write char not found");
			break;
		}
		this->write_handle_ = write_char->handle;

		auto *notify_char = service->get_characteristic(espbt::ESPBTUUID::from_raw(NOTIFY_UUID));
		if (notify_char == nullptr) {
			ESP_LOGE(TAG, "Notify char not found");
			break;
		}
		this->notify_handle_ = notify_char->handle;

		// Some packs have no auth characteristic and need no unlocking.
		auto *auth_char = service->get_characteristic(espbt::ESPBTUUID::from_raw(AUTH_UUID));
		this->auth_handle_ = auth_char != nullptr ? auth_char->handle : 0;

		ESP_LOGI(TAG, "Write handle: 0x%04X, Notify handle: 0x%04X",
		         static_cast<unsigned>(this->write_handle_),
		         static_cast<unsigned>(this->notify_handle_));

		// Register the ESP32-side notification callback.
		esp_ble_gattc_register_for_notify(this->parent_->get_gattc_if(),
		                                  this->parent_->get_remote_bda(),
		                                  notify_char->handle);
		break;
	}

	case ESP_GATTC_REG_FOR_NOTIFY_EVT: {
		if (param->reg_for_notify.status == ESP_GATT_OK) {
			ESP_LOGI(TAG, "Registered for notifications");

			// Write CCCD after register_for_notify completes.
			auto *service = this->parent_->get_service(espbt::ESPBTUUID::from_raw(SERVICE_UUID));
			if (service != nullptr) {
				auto *notify_char = service->get_characteristic(espbt::ESPBTUUID::from_raw(NOTIFY_UUID));
				if (notify_char != nullptr) {
					auto *cccd = notify_char->get_descriptor(espbt::ESPBTUUID::from_uint16(0x2902));
					if (cccd != nullptr) {
						uint8_t val[] = {0x01, 0x00};
						esp_ble_gattc_write_char_descr(
						    this->parent_->get_gattc_if(),
						    this->parent_->get_conn_id(),
						    cccd->handle, sizeof(val), val,
						    ESP_GATT_WRITE_TYPE_RSP,
						    ESP_GATT_AUTH_REQ_NONE);
						ESP_LOGI(TAG, "CCCD written");
					}
				}
			}

			// The device needs a short pause before accepting the auth command.
			this->auth_pending_      = true;
			this->auth_pending_since_ = millis();
		}
		break;
	}

	case ESP_GATTC_NOTIFY_EVT: {
		if (param->notify.handle != this->notify_handle_) {
			break;
		}

		ESP_LOGV(TAG, "NOTIFY %s", to_hex(param->notify.value, param->notify.value_len).c_str());
		if (this->active_.has_value() && this->active_->setting != nullptr) {
			ESP_LOGW(TAG, "Balancer setting: received %s", to_hex(param->notify.value, param->notify.value_len).c_str());
		}
		for (const auto &frame : this->assembler_.feed(param->notify.value, param->notify.value_len)) {
			this->handle_frame_(frame);
		}
		break;
	}

	default:
		break;
	}
}

void WattCycleBLE::authenticate_() {
	// Avoid sending the auth key more than once for the same connection.
	if (this->auth_sent_) {
		ESP_LOGD(TAG, "Auth already sent, skipping");
		return;
	}

	ESP_LOGI(TAG, "Authenticating...");

	// Write "HiLink" to the auth characteristic.
	uint8_t auth_data[] = {'H', 'i', 'L', 'i', 'n', 'k'};
	esp_err_t status = ESP_OK;
	if (this->auth_handle_ != 0) {
		status = esp_ble_gattc_write_char(
		             this->parent_->get_gattc_if(),
		             this->parent_->get_conn_id(),
		             this->auth_handle_,
		             sizeof(auth_data),
		             auth_data,
		             ESP_GATT_WRITE_TYPE_NO_RSP,  // ACK not needed: post_auth delay follows
		             ESP_GATT_AUTH_REQ_NONE);
	} else {
		ESP_LOGI(TAG, "No auth characteristic, continuing without it");
	}

	if (status == ESP_OK) {
		ESP_LOGI(TAG, "Authentication done");
		this->auth_sent_     = true;
		this->authenticated_ = true;
		this->node_state     = espbt::ClientState::ESTABLISHED;
		// Delay the first read until the BMS has accepted the auth key.
		this->post_auth_pending_ = true;
		this->post_auth_pending_since_ = millis();
	} else {
		ESP_LOGE(TAG, "Failed to send auth: %d", status);
	}
}

void WattCycleBLE::send_request_(uint32_t now) {
	Request request = this->queue_.front();
	this->queue_.pop_front();
	if (request.setting != nullptr && now - request.queued >= SETTING_MAX_WAIT) {
		ESP_LOGW(TAG, "Balancer setting: %s waited too long, nothing sent", request.setting->describe(request.raw).c_str());
		return;
	}

	auto frame = request.setting != nullptr ? build_write_u16(this->head_, request.reg, request.raw)
	             : request.write           ? build_write(this->head_, request.reg, request.value ? 1 : 0)
	                                       : build_read(this->head_, request.reg, request.extended);
	ESP_LOGV(TAG, "TX %s", to_hex(frame.data(), frame.size()).c_str());
	if (request.setting != nullptr) {
		ESP_LOGW(TAG, "Balancer setting: sending %s", to_hex(frame.data(), frame.size()).c_str());
	}

	// Leftovers of an earlier reply must not end up in this one.
	this->assembler_.reset();
	this->active_ = request;
	this->request_time_ = now;

	auto status = esp_ble_gattc_write_char(
	                  this->parent_->get_gattc_if(),
	                  this->parent_->get_conn_id(),
	                  this->write_handle_,
	                  frame.size(),
	                  frame.data(),
	                  ESP_GATT_WRITE_TYPE_NO_RSP,
	                  ESP_GATT_AUTH_REQ_NONE);
	if (status != ESP_OK) {
		ESP_LOGW(TAG, "Failed to send request for register 0x%04X: %d", request.reg, status);
		if (request.setting != nullptr) {
			this->finish_setting_(false, "not sent");
		}
		// Otherwise the timeout sends it again.
	}
}

void WattCycleBLE::handle_timeout_() {
	Request request = *this->active_;
	if (request.setting != nullptr) {
		// Not sent again: the battery may have taken it without answering.
		request.setting->set_unknown();
		this->finish_setting_(false, "no reply, so the value is unknown");
		return;
	}
	request.attempts++;

	if (request.diagnostic) {
		if (request.extended || this->diagnostics_seen_.count(request.reg) == 0) {
			ESP_LOGW(TAG, "Diagnostics: register 0x%04X %s, no reply", request.reg,
			         request.extended ? "newer form" : "older form");
		}
		this->finish_request_();
		return;
	}

	// The first question about the extension is only a test, so ask it once.
	bool testing = request.extended && this->extension_ == Extension::UNTESTED;
	uint8_t attempts = testing ? 1 : REQUEST_ATTEMPTS;
	if (!this->head_confirmed_) {
		// Older units only listen to the other head byte, so try both.
		attempts = REQUEST_ATTEMPTS * 2;
		this->head_ = this->head_ == HEAD_ALT ? HEAD_STD : HEAD_ALT;
	}

	if (request.attempts < attempts) {
		ESP_LOGD(TAG, "No reply for register 0x%04X, trying again with head 0x%02X", request.reg, this->head_);
		this->active_.reset();
		this->queue_.push_front(request);
		return;
	}
	this->fail_request_("no reply");
}

void WattCycleBLE::finish_request_() {
	this->active_.reset();
	this->request_time_ = millis();
}

void WattCycleBLE::fail_request_(const char *reason) {
	Request request = *this->active_;
	this->finish_request_();

	if (request.extended && this->extension_ == Extension::UNTESTED) {
		ESP_LOGI(TAG, "Extended readings: %s. Health and balance current stay unknown.", reason);
		this->extension_ = Extension::MISSING;
		return;
	}

	ESP_LOGW(TAG, "Register 0x%04X: %s", request.reg, reason);
	if (request.write) {
		// Read the status anyway, so that the switch shows what the battery really did.
		this->start_switch_check_(request.reg);
		return;
	}
	if (request.reg == REG_ANALOG && ++this->failed_polls_ >= MAX_FAILED_POLLS) {
		ESP_LOGW(TAG, "No readings after %u polls, reconnecting", this->failed_polls_);
		this->head_confirmed_ = false;
		this->extension_ = Extension::UNTESTED;
		this->reset_connection_();
		this->parent_->disconnect();
	}
}

void WattCycleBLE::handle_frame_(const Frame &frame) {
	if (frame.reg != REG_PRODUCT) {  // the product reply holds the serial number
		ESP_LOGD(TAG, "RX register 0x%04X function 0x%02X version %u, %zu bytes: %s", frame.reg, frame.function,
		         frame.version, frame.payload.size(), to_hex(frame.payload.data(), frame.payload.size()).c_str());
	}

	const uint8_t function = frame.function & ~FUNC_ERROR_FLAG;
	const bool expected = this->active_.has_value() && this->active_->reg == frame.reg &&
	                      function == (this->active_->write ? FUNC_WRITE : FUNC_READ);
	if (!expected) {
		// Late replies arrive here too. The next poll brings fresh values.
		return;
	}
	if (!this->head_confirmed_) {
		ESP_LOGD(TAG, "Battery answers to head 0x%02X", this->head_);
		this->head_confirmed_ = true;
	}
	if (this->active_->setting != nullptr) {
		this->finish_setting_(!frame.is_error(), frame.is_error() ? "refused by the battery" : "accepted by the battery");
		return;
	}
	if (this->active_->diagnostic) {
		this->log_diagnostics_(frame);
		this->finish_request_();
		return;
	}
	if (frame.is_error()) {
		this->fail_request_("refused by the battery");
		return;
	}
	if (this->active_->write) {
		ESP_LOGD(TAG, "Switch command accepted");
		this->start_switch_check_(frame.reg);
		this->finish_request_();
		return;
	}

	switch (frame.reg) {
	case REG_ANALOG:
		this->handle_analog_(frame);
		return;
	case REG_STATUS:
		this->handle_status_(frame);
		break;
	case REG_PRODUCT:
		this->handle_product_(frame);
		break;
	case REG_TEMP_LIMITS:
		this->handle_limits_(parse_temp_limits(frame.payload));
		break;
	case REG_CELL_SETTINGS:
		this->handle_limits_(parse_cell_settings(frame.payload));
		break;
	case REG_PROTECTION_LIMITS:
		this->handle_limits_(parse_protection_limits(frame.payload));
		break;
	default:
		break;
	}
	this->finish_request_();
}

void WattCycleBLE::handle_analog_(const Frame &frame) {
	const Request request = *this->active_;
	const float scale = this->capacity_scale_ > 0 ? this->capacity_scale_ : this->detected_capacity_scale_;
	AnalogData data;
	bool valid = parse_analog(frame.payload, scale, data);

	if (request.extended && this->extension_ == Extension::UNTESTED) {
		// Only trust the longer reply when it describes the same battery.
		if (!valid || !data.has_extension || data.cell_voltages.size() != this->cell_count_) {
			this->fail_request_("not sent by this firmware");
			return;
		}
		ESP_LOGI(TAG, "Extended readings are available");
		this->extension_ = Extension::AVAILABLE;
	}
	if (!valid) {
		this->fail_request_("unexpected layout");
		return;
	}
	this->finish_request_();
	this->failed_polls_ = 0;
	this->last_analog_ = millis();
	this->analog_live_ = true;
	this->cell_count_ = data.cell_voltages.size();

	for (size_t i = 0; i < data.cell_voltages.size() && i < this->cell_voltage_sensors_.size(); i++) {
		publish(this->cell_voltage_sensors_[i], data.cell_voltages[i]);
	}
	for (size_t i = 0; i < data.cell_temperatures.size() && i < this->cell_temperature_sensors_.size(); i++) {
		publish(this->cell_temperature_sensors_[i], data.cell_temperatures[i]);
	}
	// Both give the first of several equal cells. minmax_element would give the last highest one.
	const auto first = data.cell_voltages.begin();
	const auto lowest = std::min_element(first, data.cell_voltages.end());
	const auto highest = std::max_element(first, data.cell_voltages.end());
	float spread = (*highest - *lowest) * 1000.0f;
	publish(this->cell_spread_sensor_, spread);
	publish(this->min_cell_voltage_sensor_, *lowest);
	publish(this->max_cell_voltage_sensor_, *highest);
	publish(this->min_cell_number_sensor_, lowest - first + 1);
	publish(this->max_cell_number_sensor_, highest - first + 1);

	publish(this->mos_temperature_sensor_, data.mos_temperature);
	publish(this->pcb_temperature_sensor_, data.pcb_temperature);
	publish(this->battery_current_sensor_, data.current);
	publish(this->battery_voltage_sensor_, data.voltage);
	publish(this->battery_power_sensor_, data.voltage * data.current);
	publish(this->remaining_capacity_sensor_, data.remaining_ah);
	publish(this->total_capacity_sensor_, data.total_ah);
	publish(this->cycles_sensor_, data.cycles);
	publish(this->design_capacity_sensor_, data.design_ah);
	publish(this->soc_sensor_, data.soc);
	publish(this->soh_sensor_, data.soh);
	publish(this->cumulative_capacity_sensor_, data.cumulative_ah);
	publish(this->remaining_time_sensor_, data.remaining_minutes);
	publish(this->protection_count_sensor_, data.protection_count);
	publish(this->balance_current_sensor_, data.balance_current);

	ESP_LOGD(TAG, "%zu cells %.3f-%.3fV (%.0fmV apart), %zu cell temperatures, %.2fV, %.1fA, SOC %d%%",
	         data.cell_voltages.size(), *lowest, *highest, spread, data.cell_temperatures.size(),
	         data.voltage, data.current, data.soc.has_value() ? int(*data.soc) : -1);

	if (!data.has_extension && this->extension_ == Extension::UNTESTED && this->wants_extension_()) {
		Request extended{REG_ANALOG};
		extended.extended = true;
		this->queue_.push_back(extended);
	}
}

void WattCycleBLE::handle_status_(const Frame &frame) {
	StatusData data;
	if (!parse_status(frame.payload, data)) {
		ESP_LOGW(TAG, "Status reply has an unexpected layout");
		return;
	}
	const uint32_t now = millis();
	this->last_status_ = now;
	this->status_live_ = true;

	publish(this->battery_mode_text_sensor_, battery_mode_text(data.battery_mode));
	publish(this->protections_text_sensor_, protections_text(data));
	publish(this->warnings_text_sensor_, warnings_text(data));
	publish(this->faults_text_sensor_, faults_text(data));
	publish(this->problem_binary_sensor_, (data.status1 | data.status2 | data.status5) != 0);
	publish(this->warning_binary_sensor_, (data.warning1 | data.warning2) != 0);
	publish(this->charge_mosfet_binary_sensor_, data.charge_mosfet());
	publish(this->discharge_mosfet_binary_sensor_, data.discharge_mosfet());

	if (data.balancing.has_value()) {
		publish(this->balancing_binary_sensor_, *data.balancing != 0);
		publish(this->balancing_cells_text_sensor_, balancing_text(data));
		for (size_t i = 0; i < data.cell_count && i < this->cell_balancing_binary_sensors_.size(); i++) {
			publish(this->cell_balancing_binary_sensors_[i], data.cell_balancing(i));
		}
	}

	const bool states[2] = {data.charge_mosfet(), data.discharge_mosfet()};
	for (size_t i = 0; i < 2; i++) {
		auto &item = this->switches_[i];
		if (item.entity == nullptr) {
			continue;
		}
		if (item.pending && states[i] != item.target) {
			if (int32_t(now - item.deadline) < 0) {
				continue;  // the BMS needs a moment to report the new state
			}
			ESP_LOGW(TAG, "%s MOSFET did not turn %s", i == 0 ? "Charge" : "Discharge", ONOFF(item.target));
		}
		item.pending = false;
		item.entity->publish_state(states[i]);
	}
}

void WattCycleBLE::handle_product_(const Frame &frame) {
	ProductData data;
	if (!parse_product(frame.payload, data)) {
		// Asked again at the next poll.
		ESP_LOGW(TAG, "Unexpected product payload length: %zu", frame.payload.size());
		return;
	}
	this->product_read_ = true;
	this->detected_capacity_scale_ = capacity_scale_for_firmware(data.firmware);

	ESP_LOGI(TAG, "Product model/fw: %s", data.firmware.c_str());
	ESP_LOGI(TAG, "Product manufacturer: %s", data.manufacturer.c_str());
	ESP_LOGI(TAG, "Product serial: %s", data.serial.c_str());
	publish(this->model_or_fw_text_sensor_, data.firmware);
	publish(this->manufacturer_text_sensor_, data.manufacturer);
	publish(this->serial_text_sensor_, data.serial);
	if (!data.hardware.empty()) {
		publish(this->hardware_version_text_sensor_, data.hardware);
	}
}

void WattCycleBLE::handle_limits_(const std::vector<LimitValue> &limits) {
	if (limits.empty()) {
		ESP_LOGW(TAG, "This settings reply has an unknown layout, so its values stay unknown");
	}
	for (const auto &item : limits) {
		publish(this->limit_sensors_[item.id], item.value);
	}
}

void WattCycleBLE::request_switch(uint16_t reg, bool state) {
	const size_t index = reg == REG_CHARGE_SWITCH ? 0 : 1;
	// Only act on a battery that is answering right now.
	if (!this->authenticated_ || !this->head_confirmed_ || !this->status_live_) {
		ESP_LOGW(TAG, "Battery is not connected, switch command ignored");
		return;
	}
	ESP_LOGI(TAG, "Turning %s %s", index == 0 ? "charging" : "discharging", ONOFF(state));

	// A newer command replaces an older one that is still waiting.
	for (auto it = this->queue_.begin(); it != this->queue_.end();) {
		it = it->write && it->reg == reg ? this->queue_.erase(it) : it + 1;
	}
	Request request{reg};
	request.write = true;
	request.value = state;
	this->queue_.push_front(request);

	auto &item = this->switches_[index];
	item.pending = true;
	item.target = state;
	item.deadline = millis() + SWITCH_TIMEOUT;
}

void WattCycleBLE::request_setting(BalancerSetting *setting, uint16_t raw) {
	// Only act on a battery that is answering right now.
	if (!this->authenticated_ || !this->head_confirmed_ || !this->analog_live_ ||
	        this->node_state != espbt::ClientState::ESTABLISHED) {
		ESP_LOGW(TAG, "Balancer setting: battery is not connected, nothing sent");
		return;
	}
	// A newer value replaces an older one that is still waiting.
	for (auto it = this->queue_.begin(); it != this->queue_.end();) {
		it = it->setting == setting ? this->queue_.erase(it) : it + 1;
	}
	Request request{setting->get_register()};
	request.write = true;
	request.setting = setting;
	request.raw = raw;
	request.queued = millis();
	this->queue_.push_front(request);
}

void WattCycleBLE::finish_setting_(bool accepted, const char *result) {
	const Request request = *this->active_;
	this->finish_request_();
	ESP_LOGW(TAG, "Balancer setting: %s: %s", request.setting->describe(request.raw).c_str(), result);
	if (accepted) {
		request.setting->accepted(request.raw);
		// Read the settings again soon, so that the diagnostics show any that changed.
		this->diagnostics_time_ = millis() - DIAGNOSTICS_INTERVAL;
	}
}

void WattCycleBLE::forget_settings_() {
	if (this->active_.has_value() && this->active_->setting != nullptr) {
		this->active_->setting->set_unknown();
		ESP_LOGW(TAG, "Balancer setting: connection lost before the reply, so the value is unknown");
	}
	for (const auto &item : this->queue_) {
		if (item.setting != nullptr) {
			ESP_LOGW(TAG, "Balancer setting: connection lost, nothing sent");
		}
	}
}

void WattCycleBLE::start_switch_check_(uint16_t reg) {
	this->switch_check_time_ = millis();
	this->switches_[reg == REG_CHARGE_SWITCH ? 0 : 1].deadline = millis() + SWITCH_TIMEOUT;
}

void WattCycleBLE::drop_unconfirmed_(uint32_t now) {
	// The battery stopped answering, so stop asking and let the normal polls notice it.
	for (auto &item : this->switches_) {
		if (item.pending && int32_t(now - item.deadline) >= int32_t(CONFIRM_GRACE)) {
			ESP_LOGW(TAG, "Switch command could not be confirmed");
			item.pending = false;
		}
	}
}

void WattCycleBLE::check_availability_(uint32_t now) {
	if (this->availability_timeout_ == 0) {
		return;
	}
	if (this->analog_live_ && now - this->last_analog_ >= this->availability_timeout_) {
		ESP_LOGW(TAG, "No readings for %" PRIu32 "s, marking them unknown", this->availability_timeout_ / 1000);
		this->clear_analog_();
	}
	if (this->status_live_ && now - this->last_status_ >= this->availability_timeout_) {
		this->clear_status_();
	}
}

void WattCycleBLE::clear_analog_() {
	this->analog_live_ = false;
	this->settings_due_ = true;
	for (auto *sensor :
	        {this->battery_voltage_sensor_, this->battery_current_sensor_, this->battery_power_sensor_,
	         this->mos_temperature_sensor_, this->pcb_temperature_sensor_, this->soc_sensor_,
	         this->remaining_capacity_sensor_, this->total_capacity_sensor_, this->design_capacity_sensor_,
	         this->cycles_sensor_, this->cell_spread_sensor_, this->min_cell_voltage_sensor_,
	         this->max_cell_voltage_sensor_, this->min_cell_number_sensor_, this->max_cell_number_sensor_, this->soh_sensor_, this->cumulative_capacity_sensor_,
	         this->remaining_time_sensor_, this->protection_count_sensor_, this->balance_current_sensor_
	        }) {
		invalidate(sensor);
	}
	for (auto *sensor : this->cell_voltage_sensors_) {
		invalidate(sensor);
	}
	for (auto *sensor : this->cell_temperature_sensors_) {
		invalidate(sensor);
	}
	for (auto *sensor : this->limit_sensors_) {
		invalidate(sensor);
	}
}

void WattCycleBLE::clear_status_() {
	// A switch has no unknown state, so the two switches keep their last one.
	this->status_live_ = false;
	for (auto *sensor : {this->battery_mode_text_sensor_, this->protections_text_sensor_, this->warnings_text_sensor_,
	                     this->faults_text_sensor_, this->balancing_cells_text_sensor_
	                    }) {
		invalidate(sensor);
	}
	for (auto *sensor : {this->balancing_binary_sensor_, this->problem_binary_sensor_, this->warning_binary_sensor_,
	                     this->charge_mosfet_binary_sensor_, this->discharge_mosfet_binary_sensor_
	                    }) {
		invalidate(sensor);
	}
	for (auto *sensor : this->cell_balancing_binary_sensors_) {
		invalidate(sensor);
	}
}

bool WattCycleBLE::wants_status_() const {
	return this->battery_mode_text_sensor_ != nullptr || this->protections_text_sensor_ != nullptr ||
	       this->warnings_text_sensor_ != nullptr || this->faults_text_sensor_ != nullptr ||
	       this->balancing_cells_text_sensor_ != nullptr || this->balancing_binary_sensor_ != nullptr ||
	       !this->cell_balancing_binary_sensors_.empty() || this->problem_binary_sensor_ != nullptr ||
	       this->warning_binary_sensor_ != nullptr || this->charge_mosfet_binary_sensor_ != nullptr ||
	       this->discharge_mosfet_binary_sensor_ != nullptr || this->switches_[0].entity != nullptr ||
	       this->switches_[1].entity != nullptr;
}

bool WattCycleBLE::wants_extension_() const {
	return this->soh_sensor_ != nullptr || this->cumulative_capacity_sensor_ != nullptr ||
	       this->remaining_time_sensor_ != nullptr || this->protection_count_sensor_ != nullptr ||
	       this->balance_current_sensor_ != nullptr;
}

bool WattCycleBLE::wants_limits_(LimitId first, LimitId last) const {
	for (uint8_t id = first; id <= last; id++) {
		if (this->limit_sensors_[id] != nullptr) {
			return true;
		}
	}
	return false;
}

bool WattCycleBLE::switch_pending_() const {
	return this->switches_[0].pending || this->switches_[1].pending;
}

}  // namespace wattcycle_ble
}  // namespace esphome

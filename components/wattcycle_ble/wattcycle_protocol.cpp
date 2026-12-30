#include "wattcycle_protocol.h"

#include <algorithm>
#include <cstdio>

namespace esphome {
namespace wattcycle_ble {

static uint16_t u16(const std::vector<uint8_t> &data, size_t pos) {
	return (uint16_t(data[pos]) << 8) | data[pos + 1];
}

static uint32_t u32(const std::vector<uint8_t> &data, size_t pos) {
	return (uint32_t(u16(data, pos)) << 16) | u16(data, pos + 2);
}

uint16_t crc16(const uint8_t *data, size_t len) {
	uint16_t crc = 0xFFFF;
	for (size_t i = 0; i < len; i++) {
		crc ^= data[i];
		for (uint8_t bit = 0; bit < 8; bit++) {
			crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
		}
	}
	return crc;
}

std::string to_hex(const uint8_t *data, size_t len) {
	static const char DIGITS[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(len * 2);
	for (size_t i = 0; i < len; i++) {
		out += DIGITS[data[i] >> 4];
		out += DIGITS[data[i] & 0x0F];
	}
	return out;
}

// ---------------------------------------------------------------- frames

static void append_trailer(std::vector<uint8_t> &frame) {
	uint16_t crc = crc16(frame.data(), frame.size());
	frame.push_back(crc >> 8);
	frame.push_back(crc & 0xFF);
	frame.push_back(FRAME_TAIL);
}

std::vector<uint8_t> build_read(uint8_t head, uint16_t reg, bool extended) {
	std::vector<uint8_t> frame = {
		head, uint8_t(extended ? 0x01 : 0x00), 0x01, FUNC_READ,
		uint8_t(reg >> 8), uint8_t(reg & 0xFF),
		// A zero count is intentional: the BMS answers with the whole register.
		0x00, 0x00,
	};
	if (extended) {
		if (reg == REG_ANALOG || reg == REG_STATUS) {
			// Block length 5, address 1, up to 32 cells and 32 temperatures.
			frame.insert(frame.end(), {0x00, 0x05, 0x01, 0x00, 0x20, 0x00, 0x20});
		} else {
			frame.insert(frame.end(), {0x00, 0x00});  // an empty block
		}
	}
	append_trailer(frame);
	return frame;
}

std::vector<uint8_t> build_write(uint8_t head, uint16_t reg, uint8_t value) {
	std::vector<uint8_t> frame = {
		head, 0x00, 0x01, FUNC_WRITE, uint8_t(reg >> 8), uint8_t(reg & 0xFF), 0x00, 0x01, value,
	};
	append_trailer(frame);
	return frame;
}

std::vector<uint8_t> build_write_u16(uint8_t head, uint16_t reg, uint16_t value) {
	std::vector<uint8_t> frame = {
		head, 0x00, 0x01, FUNC_WRITE, uint8_t(reg >> 8), uint8_t(reg & 0xFF), 0x00, 0x02,
		uint8_t(value >> 8), uint8_t(value & 0xFF),
	};
	append_trailer(frame);
	return frame;
}

std::vector<Frame> FrameAssembler::feed(const uint8_t *data, size_t len) {
	this->buffer_.insert(this->buffer_.end(), data, data + len);

	std::vector<Frame> frames;
	size_t start = 0;
	while (true) {
		while (start < this->buffer_.size() && this->buffer_[start] != HEAD_STD) {
			start++;
		}
		size_t available = this->buffer_.size() - start;
		if (available < 8) {
			break;
		}

		const uint8_t *raw = this->buffer_.data() + start;
		size_t payload_len = (size_t(raw[6]) << 8) | raw[7];
		uint8_t function = raw[3] & ~FUNC_ERROR_FLAG;
		if (payload_len > MAX_PAYLOAD || (function != FUNC_READ && function != FUNC_WRITE)) {
			start++;
			continue;
		}
		size_t frame_len = payload_len + FRAME_OVERHEAD;
		if (available < frame_len) {
			break;
		}

		uint16_t received = (uint16_t(raw[frame_len - 3]) << 8) | raw[frame_len - 2];
		bool crc_ok = crc16(raw, frame_len - 3) == received;
		uint16_t reg = (uint16_t(raw[4]) << 8) | raw[5];
		// Firmware 1.x sends its status reply with a wrong, one-byte CRC.
		bool usable = crc_ok || (reg == REG_STATUS && received <= 0xFF);
		if (raw[frame_len - 1] != FRAME_TAIL || !usable) {
			start++;  // look for the next head byte
			continue;
		}

		Frame frame;
		frame.version = raw[1];
		frame.function = raw[3];
		frame.reg = reg;
		frame.crc_ok = crc_ok;
		frame.payload.assign(raw + 8, raw + 8 + payload_len);
		frames.push_back(std::move(frame));
		start += frame_len;
	}
	this->buffer_.erase(this->buffer_.begin(), this->buffer_.begin() + start);
	return frames;
}

// ------------------------------------------------------- live readings

float decode_current(uint16_t raw) {
	// Bit 15: negative (discharging). Bit 14: value is in 0.1 A.
	float value = raw & 0x3FFF;
	if (raw & 0x4000) {
		value /= 10.0f;
	}
	return (raw & 0x8000) != 0 && value != 0.0f ? -value : value;
}

float decode_temperature(uint16_t raw) {
	return (int(raw) - 2730) / 10.0f;
}

float capacity_scale_for_firmware(const std::string &firmware) {
	// Looks for a version at the end: "1.1" or "CLY-5673-V1.3".
	size_t pos = firmware.size();
	while (pos > 0 && firmware[pos - 1] >= '0' && firmware[pos - 1] <= '9') {
		pos--;
	}
	bool is_v1 = pos < firmware.size() && pos >= 2 && firmware[pos - 1] == '.' && firmware[pos - 2] == '1' &&
	             (pos == 2 || firmware[pos - 3] < '0' || firmware[pos - 3] > '9');
	return is_v1 ? 1.0f : 0.1f;
}

bool parse_analog(const std::vector<uint8_t> &payload, float capacity_scale, AnalogData &out) {
	out = AnalogData();
	const size_t len = payload.size();
	if (len < 1 || payload[0] == 0 || payload[0] > MAX_CELLS) {
		return false;
	}
	const uint8_t cells = payload[0];
	size_t pos = 1;
	if (pos + cells * 2 + 1 > len) {
		return false;
	}
	for (uint8_t i = 0; i < cells; i++, pos += 2) {
		out.cell_voltages.push_back(u16(payload, pos) / 1000.0f);
	}

	const uint8_t temperatures = payload[pos++];
	if (temperatures > MAX_TEMPERATURES || pos + temperatures * 2 + 4 > len) {
		return false;
	}
	for (uint8_t i = 0; i < temperatures; i++, pos += 2) {
		float value = decode_temperature(u16(payload, pos));
		if (i == 0) {
			out.mos_temperature = value;
		} else if (i == 1) {
			out.pcb_temperature = value;
		} else {
			out.cell_temperatures.push_back(value);
		}
	}

	// `base` is the current. Later fields are optional and sit at fixed offsets from it.
	const size_t base = pos;
	out.current = decode_current(u16(payload, base));
	out.voltage = u16(payload, base + 2) / 100.0f;

	auto has = [&](size_t offset, size_t size) { return base + offset + size <= len; };
	if (has(4, 2)) {
		out.remaining_ah = u16(payload, base + 4) * capacity_scale;
	}
	if (has(6, 2)) {
		out.total_ah = u16(payload, base + 6) * capacity_scale;
	}
	if (has(8, 2)) {
		out.cycles = u16(payload, base + 8);
	}
	if (has(10, 2)) {
		out.design_ah = u16(payload, base + 10) * capacity_scale;
	}
	if (has(12, 2)) {
		out.soc = u16(payload, base + 12);
	}
	if (has(14, 2)) {
		out.has_extension = true;
		uint16_t soh = u16(payload, base + 14);
		if (soh <= 100) {
			out.soh = soh;
		}
	}
	if (has(16, 4)) {
		out.cumulative_ah = u32(payload, base + 16) * capacity_scale;
	}
	if (has(20, 4)) {
		int32_t minutes = int32_t(u32(payload, base + 20));
		if (minutes >= 0) {
			out.remaining_minutes = minutes;
		}
	}
	// +24 minutes until sleep, +28 emergency time: not used.
	if (has(26, 2)) {
		out.protection_count = u16(payload, base + 26);
	}
	if (has(30, 2)) {
		out.balance_current = decode_current(u16(payload, base + 30));
	}
	return true;
}

bool parse_status(const std::vector<uint8_t> &payload, StatusData &out) {
	out = StatusData();
	const size_t len = payload.size();
	if (len < 1 || payload[0] == 0 || payload[0] > MAX_CELLS) {
		return false;
	}
	const size_t cells = payload[0];
	if (cells + 1 >= len) {
		return false;
	}
	const size_t temperatures = payload[cells + 1];
	const size_t base = cells + temperatures;
	if (temperatures > MAX_TEMPERATURES || base + 14 >= len) {
		return false;
	}

	out.cell_count = cells;
	out.battery_mode = payload[base + 5];
	out.status1 = payload[base + 6];
	out.status2 = payload[base + 7];
	out.status3 = payload[base + 8];
	out.status5 = payload[base + 10];
	out.warning1 = payload[base + 13];
	out.warning2 = payload[base + 14];

	const size_t mask_bytes = (cells + 7) / 8;
	if (base + 15 + mask_bytes <= len) {
		uint32_t mask = 0;
		for (size_t i = 0; i < mask_bytes; i++) {
			mask |= uint32_t(payload[base + 15 + i]) << (8 * i);
		}
		if (cells < 32) {
			mask &= (uint32_t(1) << cells) - 1;
		}
		out.balancing = mask;
	}
	return true;
}

static std::string text_field(const std::vector<uint8_t> &payload, size_t pos, size_t size) {
	std::string out;
	for (size_t i = pos; i < pos + size && i < payload.size() && payload[i] != 0; i++) {
		if (payload[i] >= 0x20 && payload[i] < 0x7F) {
			out += char(payload[i]);
		}
	}
	while (!out.empty() && out.back() == ' ') {
		out.pop_back();
	}
	out.erase(0, std::min(out.find_first_not_of(' '), out.size()));
	return out;
}

bool parse_product(const std::vector<uint8_t> &payload, ProductData &out) {
	out = ProductData();
	if (payload.size() < 60) {
		return false;
	}
	out.firmware = text_field(payload, 0, 20);
	out.manufacturer = text_field(payload, 20, 20);
	out.serial = text_field(payload, 40, 20);
	if (payload.size() >= 80) {
		out.hardware = text_field(payload, 60, 20);
	}
	return true;
}

// --------------------------------------------------- configured limits

/// Reads "value, maximum, minimum". The BMS can hold a value outside the range that it gives,
/// so the range only has to make sense, and the value has to be plausible for its kind.
static void add_checked(std::vector<LimitValue> &out, LimitId id, const std::vector<uint8_t> &payload, size_t pos,
                        float (*decode)(uint16_t), float lowest, float highest) {
	if (pos + 6 > payload.size()) {
		return;
	}
	float value = decode(u16(payload, pos));
	float maximum = decode(u16(payload, pos + 2));
	float minimum = decode(u16(payload, pos + 4));
	if (minimum < maximum && value >= lowest && value <= highest) {
		out.push_back({id, value});
	}
}

static float decode_v3(uint16_t raw) { return raw / 1000.0f; }
static float decode_v2(uint16_t raw) { return raw / 100.0f; }
static float decode_plain(uint16_t raw) { return raw; }
static float decode_current_limit(uint16_t raw) { return decode_current(raw & 0x7FFF); }

std::vector<LimitValue> parse_temp_limits(const std::vector<uint8_t> &payload) {
	std::vector<LimitValue> out;
	// Five items of 12 bytes: the limit and its range, then the recovery value and its range.
	for (uint8_t i = 0; i < 5; i++) {
		add_checked(out, LimitId(LIMIT_CHARGE_HIGH_TEMP + i * 2), payload, i * 12, decode_temperature, -50, 150);
		add_checked(out, LimitId(LIMIT_CHARGE_HIGH_TEMP_RECOVERY + i * 2), payload, i * 12 + 6, decode_temperature,
		            -50, 150);
	}
	return out;
}

std::vector<LimitValue> parse_protection_limits(const std::vector<uint8_t> &payload) {
	std::vector<LimitValue> out;
	// Four voltage items of 15 bytes: limit and range, recovery and range, delay and range.
	for (uint8_t i = 0; i < 4; i++) {
		auto decode = i < 2 ? decode_v3 : decode_v2;
		float lowest = i < 2 ? 1.5f : 5.0f;
		float highest = i < 2 ? 4.5f : 144.0f;
		add_checked(out, LimitId(LIMIT_CELL_OVERVOLTAGE + i * 2), payload, i * 15, decode, lowest, highest);
		add_checked(out, LimitId(LIMIT_CELL_OVERVOLTAGE_RECOVERY + i * 2), payload, i * 15 + 6, decode, lowest,
		            highest);
	}
	// Six bytes of cell difference protection, then current items of 9 bytes: limit and range, delay and range.
	for (uint8_t i = 0; i < 3; i++) {
		add_checked(out, LimitId(LIMIT_CHARGE_CURRENT + i), payload, 66 + i * 9, decode_current_limit, 1, 1500);
	}
	return out;
}

static const size_t POS_SOC = 7;
static const size_t POS_BALANCE_START_VOLTAGE = 19;
static const size_t POS_BALANCE_START_DIFF = 25;
static const size_t POS_SLEEP_TIMEOUT = 31;
static const size_t POS_MEASURED_CURRENT = 37;

std::vector<LimitValue> parse_cell_settings(const std::vector<uint8_t> &payload) {
	// One unknown byte, then "value, maximum, minimum" for design capacity, SOC, cell base voltage,
	// balance start voltage, balance start difference and sleep timeout. This is the order of the
	// matching write registers 51 to 56.
	std::vector<LimitValue> out;
	add_checked(out, LIMIT_BALANCE_START_VOLTAGE, payload, POS_BALANCE_START_VOLTAGE, decode_v3, 1.5f, 4.5f);
	add_checked(out, LIMIT_BALANCE_START_DIFF, payload, POS_BALANCE_START_DIFF, decode_plain, 1, 1000);
	add_checked(out, LIMIT_SLEEP_TIMEOUT, payload, POS_SLEEP_TIMEOUT, decode_plain, 0, 65535);
	// Values from another layout can pass one range check, but hardly all three.
	if (out.size() != 3) {
		out.clear();
	}
	return out;
}

static bool read_setting(const std::vector<uint8_t> &payload, size_t pos, SettingValue &out) {
	out.value = u16(payload, pos);
	out.maximum = u16(payload, pos + 2);
	out.minimum = u16(payload, pos + 4);
	return out.value >= out.minimum && out.value <= out.maximum;
}

bool parse_balance_settings(const std::vector<uint8_t> &payload, BalanceSettings &out) {
	out = BalanceSettings();
	return !parse_cell_settings(payload).empty() &&
	       read_setting(payload, POS_BALANCE_START_VOLTAGE, out.start_voltage) &&
	       read_setting(payload, POS_BALANCE_START_DIFF, out.start_diff);
}

bool other_settings_changed(const std::vector<uint8_t> &before, const std::vector<uint8_t> &after, uint16_t reg) {
	if (before.size() != after.size()) {
		return true;
	}
	const size_t written = reg == REG_BALANCE_START_VOLTAGE ? POS_BALANCE_START_VOLTAGE : POS_BALANCE_START_DIFF;
	for (size_t i = 0; i < before.size(); i++) {
		bool ignored = false;
		for (size_t pos : {written, POS_SOC, POS_MEASURED_CURRENT}) {
			ignored = ignored || i == pos || i == pos + 1;
		}
		if (!ignored && before[i] != after[i]) {
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------- text

static void add_flags(std::string &out, uint8_t bits, const char *const names[8]) {
	for (uint8_t i = 0; i < 8; i++) {
		if ((bits >> i & 1) == 0) {
			continue;
		}
		if (!out.empty()) {
			out += ", ";
		}
		if (names[i] != nullptr) {
			out += names[i];
		} else {
			char buf[16];
			snprintf(buf, sizeof(buf), "unknown bit %u", i);
			out += buf;
		}
	}
}

static const char *const VOLTAGE_FLAGS[8] = {
	"cell overvoltage", "cell undervoltage", "pack overvoltage", "pack undervoltage",
	"charge overcurrent", "discharge overcurrent", "short circuit or hardware", "charge voltage high",
};
static const char *const PROTECTION_TEMP_FLAGS[8] = {
	"charge overtemperature", "discharge overtemperature", "charge undertemperature", "discharge undertemperature",
	"MOSFET overtemperature", "ambient overtemperature", "ambient undertemperature", nullptr,
};
// The last three are in another order than in the protections.
static const char *const WARNING_TEMP_FLAGS[8] = {
	"charge overtemperature", "discharge overtemperature", "charge undertemperature", "discharge undertemperature",
	"ambient overtemperature", "ambient undertemperature", "MOSFET overtemperature", nullptr,
};
static const char *const FAULT_FLAGS[8] = {
	"charge MOSFET", "discharge MOSFET", "temperature sensor", nullptr, "cell voltage sensing",
	nullptr, nullptr, nullptr,
};

std::string protections_text(const StatusData &status) {
	std::string out;
	add_flags(out, status.status1, VOLTAGE_FLAGS);
	add_flags(out, status.status2, PROTECTION_TEMP_FLAGS);
	return out.empty() ? "none" : out;
}

std::string warnings_text(const StatusData &status) {
	std::string out;
	add_flags(out, status.warning1, VOLTAGE_FLAGS);
	add_flags(out, status.warning2, WARNING_TEMP_FLAGS);
	return out.empty() ? "none" : out;
}

std::string faults_text(const StatusData &status) {
	std::string out;
	add_flags(out, status.status5, FAULT_FLAGS);
	return out.empty() ? "none" : out;
}

std::string balancing_text(const StatusData &status) {
	std::string out;
	for (uint8_t i = 0; i < status.cell_count; i++) {
		if (status.cell_balancing(i)) {
			if (!out.empty()) {
				out += ", ";
			}
			out += std::to_string(i + 1);
		}
	}
	return out.empty() ? "none" : out;
}

std::string battery_mode_text(uint8_t mode) {
	switch (mode) {
	case 0:
		return "standby";
	case 1:
		return "charging";
	case 2:
		return "discharging";
	default:
		return "mode " + std::to_string(mode);
	}
}

}  // namespace wattcycle_ble
}  // namespace esphome

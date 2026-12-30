#pragma once

// WattCycle / TDT BMS wire protocol: frames and payloads only.
// No ESPHome and no Bluetooth here, so tests/ can build it on a PC.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace esphome {
namespace wattcycle_ble {

// Request heads. Replies always start with 0x7E.
static const uint8_t HEAD_ALT = 0x1E;
static const uint8_t HEAD_STD = 0x7E;
static const uint8_t FRAME_TAIL = 0x0D;

static const uint8_t FUNC_READ = 0x03;
static const uint8_t FUNC_WRITE = 0x06;
static const uint8_t FUNC_ERROR_FLAG = 0x80;

static const uint16_t REG_TEMP_LIMITS = 0x0001;
static const uint16_t REG_CONNECTION = 0x001E;
static const uint16_t REG_CELL_SETTINGS = 0x0032;
static const uint16_t REG_PROTECTION_LIMITS = 0x0046;
static const uint16_t REG_CHARGE_SWITCH = 0x0082;
static const uint16_t REG_DISCHARGE_SWITCH = 0x0083;
static const uint16_t REG_ANALOG = 0x008C;
static const uint16_t REG_STATUS = 0x008D;
static const uint16_t REG_PRODUCT = 0x0092;
// The app writes the active balancer's settings here. A 48 V pack with firmware 1.x refused to
// read them, so only the diagnostics ask for them. The other settings are read at the round
// number below their write registers (51 to 57 at 50, 71 to 89 at 70), which would be 500 here.
static const uint16_t REG_SYSTEM_SETTINGS = 0x01F4;
static const uint16_t REG_ACTIVE_BALANCE_MODE = 0x01FD;
static const uint16_t REG_ACTIVE_BALANCE_START_DIFF = 0x01FE;
static const uint16_t REG_ACTIVE_BALANCE_STOP_VOLTAGE = 0x01FF;
static const uint16_t REG_ACTIVE_BALANCE_CURRENT = 0x0200;
// Unknown registers around the live readings. Only the diagnostics read them, to look for values
// that no project has described, such as the balancing current.
static const uint16_t UNKNOWN_REGISTERS[] = {0x008E, 0x008F, 0x0090, 0x0091, 0x0093, 0x0094, 0x0095};

static const size_t FRAME_OVERHEAD = 11;  // 8 header + 2 CRC + 1 tail
static const size_t MAX_PAYLOAD = 512;
static const uint8_t MAX_CELLS = 32;
static const uint8_t MAX_TEMPERATURES = 32;

uint16_t crc16(const uint8_t *data, size_t len);
std::string to_hex(const uint8_t *data, size_t len);
/// Zeroes text of eight or more letters and digits, which may be a serial number. Returns true if
/// there was any.
bool hide_text(std::vector<uint8_t> &payload);

/// Read request. `extended` uses the newer request form with an info block. Newer
/// firmware may need it before it sends the health and balancing fields of REG_ANALOG.
std::vector<uint8_t> build_read(uint8_t head, uint16_t reg, bool extended = false);
/// One-byte write, as used by the charge and discharge switches.
std::vector<uint8_t> build_write(uint8_t head, uint16_t reg, uint8_t value);
/// Two-byte write, as used by the settings.
std::vector<uint8_t> build_write_u16(uint8_t head, uint16_t reg, uint16_t value);

struct Frame {
	uint8_t version{0};
	uint8_t function{0};
	uint16_t reg{0};
	std::vector<uint8_t> payload;
	bool crc_ok{true};

	bool is_error() const { return (this->function & FUNC_ERROR_FLAG) != 0; }
};

/// Puts BLE notifications back together and drops anything damaged.
class FrameAssembler {
public:
	void reset() { this->buffer_.clear(); }
	std::vector<Frame> feed(const uint8_t *data, size_t len);

protected:
	std::vector<uint8_t> buffer_;
};

struct AnalogData {
	std::vector<float> cell_voltages;  // V
	std::optional<float> mos_temperature;
	std::optional<float> pcb_temperature;
	std::vector<float> cell_temperatures;
	float current{0};  // A, positive while charging
	float voltage{0};  // V
	// Everything below is missing in some firmware versions.
	std::optional<float> remaining_ah;
	std::optional<float> total_ah;
	std::optional<uint16_t> cycles;
	std::optional<float> design_ah;
	std::optional<uint16_t> soc;
	std::optional<uint16_t> soh;
	std::optional<float> cumulative_ah;
	std::optional<int32_t> remaining_minutes;
	std::optional<uint16_t> protection_count;
	std::optional<float> balance_current;

	/// True when the reply carried anything after SOC.
	bool has_extension{false};
};

struct StatusData {
	uint8_t cell_count{0};
	uint8_t battery_mode{0};
	uint8_t status1{0};   // voltage and current protections
	uint8_t status2{0};   // temperature protections
	uint8_t status3{0};   // MOSFET state
	uint8_t status5{0};   // hardware faults
	uint8_t warning1{0};
	uint8_t warning2{0};
	std::optional<uint32_t> balancing;  // bit 0 = cell 1

	bool charge_mosfet() const { return (this->status3 & 0x02) != 0; }
	bool discharge_mosfet() const { return (this->status3 & 0x04) != 0; }
	bool cell_balancing(uint8_t cell) const {
		return this->balancing.has_value() && ((*this->balancing >> cell) & 1) != 0;
	}
};

struct ProductData {
	std::string firmware;
	std::string manufacturer;
	std::string serial;
	std::string hardware;  // only in the long reply
};

/// Limits configured in the BMS. The order matches LIMITS in __init__.py.
enum LimitId : uint8_t {
	LIMIT_CELL_OVERVOLTAGE = 0,
	LIMIT_CELL_OVERVOLTAGE_RECOVERY,
	LIMIT_CELL_UNDERVOLTAGE,
	LIMIT_CELL_UNDERVOLTAGE_RECOVERY,
	LIMIT_PACK_OVERVOLTAGE,
	LIMIT_PACK_OVERVOLTAGE_RECOVERY,
	LIMIT_PACK_UNDERVOLTAGE,
	LIMIT_PACK_UNDERVOLTAGE_RECOVERY,
	LIMIT_CHARGE_CURRENT,
	LIMIT_DISCHARGE_CURRENT,
	LIMIT_DISCHARGE_CURRENT_2,
	LIMIT_CHARGE_HIGH_TEMP,
	LIMIT_CHARGE_HIGH_TEMP_RECOVERY,
	LIMIT_CHARGE_LOW_TEMP,
	LIMIT_CHARGE_LOW_TEMP_RECOVERY,
	LIMIT_DISCHARGE_HIGH_TEMP,
	LIMIT_DISCHARGE_HIGH_TEMP_RECOVERY,
	LIMIT_DISCHARGE_LOW_TEMP,
	LIMIT_DISCHARGE_LOW_TEMP_RECOVERY,
	LIMIT_MOS_HIGH_TEMP,
	LIMIT_MOS_HIGH_TEMP_RECOVERY,
	LIMIT_BALANCE_START_VOLTAGE,
	LIMIT_BALANCE_START_DIFF,
	LIMIT_SLEEP_TIMEOUT,
	LIMIT_COUNT,
};

struct LimitValue {
	LimitId id;
	float value;
};

float decode_current(uint16_t raw);
float decode_temperature(uint16_t raw);

/// Firmware 1.x sends capacities in Ah, everything else in 0.1 Ah.
float capacity_scale_for_firmware(const std::string &firmware);

bool parse_analog(const std::vector<uint8_t> &payload, float capacity_scale, AnalogData &out);
bool parse_status(const std::vector<uint8_t> &payload, StatusData &out);
bool parse_product(const std::vector<uint8_t> &payload, ProductData &out);

/// Each limit is sent together with a range. A limit is left out when its range or
/// its value makes no sense, because then the firmware uses another layout.
std::vector<LimitValue> parse_temp_limits(const std::vector<uint8_t> &payload);
std::vector<LimitValue> parse_cell_settings(const std::vector<uint8_t> &payload);
std::vector<LimitValue> parse_protection_limits(const std::vector<uint8_t> &payload);

/// Comma-separated names of the active flags, or "none".
std::string protections_text(const StatusData &status);
std::string warnings_text(const StatusData &status);
std::string faults_text(const StatusData &status);
std::string balancing_text(const StatusData &status);
std::string battery_mode_text(uint8_t mode);

}  // namespace wattcycle_ble
}  // namespace esphome

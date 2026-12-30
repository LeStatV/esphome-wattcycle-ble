// Runs on a PC, without ESPHome:
//   g++ -std=c++17 -Wall -Wextra -Icomponents/wattcycle_ble tests/test_protocol.cpp
//     components/wattcycle_ble/wattcycle_protocol.cpp -o /tmp/test_protocol && /tmp/test_protocol
//
// Frames marked "captured" were recorded from real batteries by other projects:
//   [A] patman15/aiobmsble, tests/bms/test_tdt_bms.py
//   [Q] qume/wattcycle_ble, tests/test_protocol.py
//   [B] crstophr/bluepowmon, tests/test_wattcycle.py, tests/test_decode.py and docs
//   [S] StephenVivash/Common, BtHack/Tests
// Everything marked "built" is made up here, because nobody has published such a reply.

#include "wattcycle_protocol.h"

#include <cmath>
#include <cstdio>

using namespace esphome::wattcycle_ble;

static int failures = 0;

static void check(bool ok, const char *what, int line) {
	if (!ok) {
		printf("FAIL line %d: %s\n", line, what);
		failures++;
	}
}
#define CHECK(cond) check((cond), #cond, __LINE__)
#define CHECK_NEAR(a, b) check(std::fabs(double(a) - double(b)) < 0.0006, #a " == " #b, __LINE__)
#define CHECK_TEXT(a, b) \
	do { \
		std::string got = (a); \
		check(got == (b), (std::string(#a " == " #b ", got ") + got).c_str(), __LINE__); \
	} while (0)

static std::vector<uint8_t> hex(const std::string &text) {
	std::vector<uint8_t> out;
	for (size_t i = 0; i + 1 < text.size(); i += 2) {
		out.push_back(uint8_t(std::stoi(text.substr(i, 2), nullptr, 16)));
	}
	return out;
}

static std::vector<Frame> feed(const std::vector<uint8_t> &data, size_t chunk = 20) {
	FrameAssembler assembler;
	std::vector<Frame> frames;
	for (size_t pos = 0; pos < data.size(); pos += chunk) {
		auto got = assembler.feed(data.data() + pos, std::min(chunk, data.size() - pos));
		frames.insert(frames.end(), got.begin(), got.end());
	}
	return frames;
}

static Frame one(const std::string &text) {
	auto frames = feed(hex(text));
	check(frames.size() == 1, ("one frame in " + text).c_str(), __LINE__);
	return frames.empty() ? Frame() : frames[0];
}

static AnalogData analog(const std::string &text, float scale = 0.1f) {
	AnalogData data;
	check(parse_analog(one(text).payload, scale, data), ("analog " + text).c_str(), __LINE__);
	return data;
}

static StatusData status(const std::string &text) {
	StatusData data;
	check(parse_status(one(text).payload, data), ("status " + text).c_str(), __LINE__);
	return data;
}

static void append16(std::vector<uint8_t> &out, uint16_t value) {
	out.push_back(value >> 8);
	out.push_back(value & 0xFF);
}

static float limit(const std::vector<LimitValue> &limits, LimitId id) {
	for (const auto &item : limits) {
		if (item.id == id) {
			return item.value;
		}
	}
	return NAN;
}

// [A] captured, 16 cells and 6 temperatures, 100 Ah
static const char *const A16_V00_ANALOG =
	"7e000103008c003c100ce30ce60cde0cde0cdd0cde0cdd0cdc0cdc0cda0cde0cde0cde0cdd0cdf0cde060b5e0b6f0b5e0b5e0b5e0b66"
	"c039149603df043b000803e8005b2b9c0d";
static const char *const A16_V00_STATUS =
	"7e000103008d00271000000000000000000000000000000000060000000000000000000200000e01000018000000000b7b0d";
static const char *const A16_V00_PRODUCT =
	"7e0001030092003c363033325f3130303136533030305f4c5f34310000000000000000000000000000000000000000003630333236303136"
	"32303732373030303100000050010d";
static const char *const A16_V04_ANALOG =
	"7e040103008c003c100cb20cb80cb50cb80cb40cb60cb80cb90cb50cb90cb90cb90cba0cb70cb70cb8060ba90ba60bb80bae0bc20bbb"
	"c0a21460028504fa00d504b000332fb40d";
static const char *const A16_V04_STATUS =
	"7e040103008d00271000000000000000000000000000000000060000000000000000000200000efe000000000000003f560d";
static const char *const A16_V11_ANALOG =
	"7e000103008c003c100cf50cf20cf30cf30cf00cf40cf20cf00cf20cf30cf20cf10cf10cf10cf20cef060bb80bcc0bae0bae0bae0bae"
	"000514b700310063000c0064003213620d";
static const char *const A16_V11_STATUS =
	"7e000103008d00311000000000000000000000000000000000060000f1f1f1f1000000010000060000000000000000d5000000000000"
	"00000000520d";
static const char *const A16_V13_ANALOG =
	"7e000103008c003c100cf40cf40cf40cf40cf30cf20cf50cf30cf30cf40cf30cf20cf50cf40cf30cf5060bea0bfe0bcc0bcc0bcc0bcc"
	"400014ba00190032000100320032a3bd0d";

static void test_requests() {
	// [B], [S] captured from the phone app, except the 0x7E reads and writes, which come from [Q] and [S].
	CHECK_TEXT(to_hex(build_read(HEAD_ALT, REG_ANALOG).data(), 11), "1E000103008C0000B1440D");
	CHECK_TEXT(to_hex(build_read(HEAD_STD, REG_ANALOG).data(), 11), "7E000103008C000099420D");
	CHECK_TEXT(to_hex(build_read(HEAD_ALT, REG_TEMP_LIMITS).data(), 11), "1E000103000100009AD40D");
	CHECK_TEXT(to_hex(build_write(HEAD_ALT, REG_CHARGE_SWITCH, 0).data(), 12), "1E00010600820001001EB20D");
	CHECK_TEXT(to_hex(build_write(HEAD_ALT, REG_CHARGE_SWITCH, 1).data(), 12), "1E0001060082000101DE730D");
	CHECK_TEXT(to_hex(build_write(HEAD_ALT, REG_DISCHARGE_SWITCH, 0).data(), 12), "1E0001060083000100E2B30D");
	CHECK_TEXT(to_hex(build_write(HEAD_ALT, REG_DISCHARGE_SWITCH, 1).data(), 12), "1E000106008300010122720D");
	CHECK_TEXT(to_hex(build_write(HEAD_STD, REG_DISCHARGE_SWITCH, 1).data(), 12), "7E000106008300010120DA0D");

	// Two-byte writes that the app sent to a 12 V pack [B]: sleep timeout and cell overvoltage limit.
	CHECK_TEXT(to_hex(build_write_u16(HEAD_ALT, 0x0038, 15).data(), 13), "1E00010600380002000FAAF70D");
	CHECK_TEXT(to_hex(build_write_u16(HEAD_ALT, 0x0047, 3650).data(), 13), "1E000106004700020E4235260D");
	// Accepted by a 48 V rack pack with firmware 1001_10016SW11L0829.
	CHECK_TEXT(to_hex(build_write_u16(HEAD_STD, REG_ACTIVE_BALANCE_START_DIFF, 12).data(), 13),
	           "7E00010601FE0002000CD53D0D");
	Frame setting_ack = one("7E00010601FE00007E2F0D");
	CHECK(!setting_ack.is_error() && setting_ack.reg == REG_ACTIVE_BALANCE_START_DIFF && setting_ack.payload.empty());
	// Never tried on a battery. A 48 V rack pack sends 3.0 A as 401E at the end of register 50.
	CHECK(encode_current(3.0f) == 0x401E && encode_current(2.0f) == 0x4014 && encode_current(1.0f) == 0x400A);
	for (int tenths = 10; tenths <= 30; tenths++) {
		CHECK_NEAR(decode_current(encode_current(tenths / 10.0f)), tenths / 10.0);
	}
	CHECK_TEXT(to_hex(build_write_u16(HEAD_STD, REG_ACTIVE_BALANCE_CURRENT, encode_current(2.5f)).data(), 10),
	           "7E000106020000024019");
	CHECK_TEXT(to_hex(build_write_u16(HEAD_STD, REG_ACTIVE_BALANCE_MODE, ACTIVE_BALANCE_OFF).data(), 10),
	           "7E00010601FD00020008");
	// Same form, not seen in any capture.
	CHECK_TEXT(to_hex(build_write_u16(HEAD_ALT, REG_ACTIVE_BALANCE_START_DIFF, 12).data(), 13),
	           "1E00010601FE0002000C6B3E0D");

	// Layout from the protocol notes of [Q]; no capture of it exists.
	auto extended = build_read(HEAD_ALT, REG_ANALOG, true);
	CHECK(extended.size() == 18);
	CHECK_TEXT(to_hex(extended.data(), 15), "1E010103008C000000050100200020");
	CHECK(extended.back() == FRAME_TAIL);
	extended = build_read(HEAD_ALT, REG_CELL_SETTINGS, true);
	CHECK(extended.size() == 13);
	CHECK_TEXT(to_hex(extended.data(), 10), "1E010103003200000000");

	Frame ack = one("7e000106008200005aef0d");  // [B] captured
	CHECK(ack.function == FUNC_WRITE && ack.reg == REG_CHARGE_SWITCH && ack.payload.empty() && !ack.is_error());
}

static void test_frames() {
	// Any notification size gives the same single frame.
	for (size_t chunk = 1; chunk <= 80; chunk++) {
		auto frames = feed(hex(A16_V00_ANALOG), chunk);
		check(frames.size() == 1 && frames[0].payload.size() == 60, "chunk size", __LINE__);
	}
	// Two frames in one go, with noise around them.
	auto data = hex(std::string("007e01") + A16_V00_ANALOG + A16_V00_STATUS + "7e");
	auto frames = feed(data, data.size());
	CHECK(frames.size() == 2);
	CHECK(frames.size() == 2 && frames[1].reg == REG_STATUS);
	// [A] captured: a clock-set frame in the middle of other traffic.
	frames = feed(hex("0e2c0003a1de060a03203d31007ddfc5a56f9b9aaf0e19150004001214007e0001060095000707e80b160e0708c9410d79f725"));
	CHECK(frames.size() == 1 && frames[0].reg == 0x95);

	// A flipped bit, a wrong tail and a cut frame give nothing.
	data = hex(A16_V00_ANALOG);
	data[20] ^= 1;
	CHECK(feed(data).empty());
	data = hex(A16_V00_ANALOG);
	data.back() = 0;
	CHECK(feed(data).empty());
	data = hex(A16_V00_ANALOG);
	data.pop_back();
	CHECK(feed(data).empty());
	// A damaged frame does not hide the next one.
	data = hex(A16_V00_ANALOG);
	data[20] ^= 1;
	auto good = hex(A16_V00_STATUS);
	data.insert(data.end(), good.begin(), good.end());
	CHECK(feed(data).size() == 1);

	// Firmware 1.x status reply with its wrong CRC is accepted, but marked.
	CHECK(!one(A16_V11_STATUS).crc_ok);
	CHECK(one(A16_V00_STATUS).crc_ok);

	// Built: the BMS refuses a read.
	std::vector<uint8_t> error = {0x7E, 0x00, 0x01, 0x83, 0x00, 0x32, 0x00, 0x00};
	uint16_t crc = crc16(error.data(), error.size());
	append16(error, crc);
	error.push_back(FRAME_TAIL);
	frames = feed(error);
	CHECK(frames.size() == 1 && frames[0].is_error());
}

static void test_16_cells() {
	AnalogData data = analog(A16_V00_ANALOG);
	CHECK(data.cell_voltages.size() == 16 && data.cell_temperatures.size() == 4);
	CHECK_NEAR(data.cell_voltages[0], 3.299);
	CHECK_NEAR(data.cell_voltages[15], 3.294);
	CHECK_NEAR(*data.mos_temperature, 18.0);
	CHECK_NEAR(*data.pcb_temperature, 19.7);
	CHECK_NEAR(data.cell_temperatures[3], 18.8);
	CHECK_NEAR(data.current, -5.7);
	CHECK_NEAR(data.voltage, 52.70);
	CHECK_NEAR(*data.remaining_ah, 99.1);
	CHECK_NEAR(*data.total_ah, 108.3);
	CHECK(*data.cycles == 8 && *data.soc == 91);
	CHECK_NEAR(*data.design_ah, 100.0);
	// Not sent by this firmware, so unknown and not 0.
	CHECK(!data.has_extension && !data.soh && !data.cumulative_ah && !data.remaining_minutes);
	CHECK(!data.protection_count && !data.balance_current);

	StatusData state = status(A16_V00_STATUS);
	CHECK(state.cell_count == 16 && state.battery_mode == 2);
	CHECK(state.charge_mosfet() && state.discharge_mosfet());
	CHECK(state.balancing.has_value() && *state.balancing == 0);
	CHECK_TEXT(protections_text(state), "none");
	CHECK_TEXT(warnings_text(state), "none");
	CHECK_TEXT(faults_text(state), "none");
	CHECK_TEXT(balancing_text(state), "none");
	CHECK_TEXT(battery_mode_text(state.battery_mode), "discharging");

	ProductData product;
	CHECK(parse_product(one(A16_V00_PRODUCT).payload, product));
	CHECK_TEXT(product.firmware, "6032_10016S000_L_41");
	CHECK_TEXT(product.manufacturer, "");
	CHECK_TEXT(product.serial, "60326016207270001");
	CHECK_NEAR(capacity_scale_for_firmware(product.firmware), 0.1);

	data = analog(A16_V04_ANALOG);
	CHECK_NEAR(data.current, -16.2);
	CHECK_NEAR(*data.remaining_ah, 64.5);
	CHECK(*data.cycles == 213);
	CHECK(status(A16_V04_STATUS).battery_mode == 2);
}

static void test_firmware_1x() {
	CHECK_NEAR(capacity_scale_for_firmware("1.1"), 1.0);
	CHECK_NEAR(capacity_scale_for_firmware("CLY-5673-V1.3"), 1.0);
	CHECK_NEAR(capacity_scale_for_firmware("V11.3"), 0.1);
	CHECK_NEAR(capacity_scale_for_firmware("V2.1"), 0.1);
	CHECK_NEAR(capacity_scale_for_firmware("1."), 0.1);
	CHECK_NEAR(capacity_scale_for_firmware("WT12_20004SW10_L447"), 0.1);
	CHECK_NEAR(capacity_scale_for_firmware(""), 0.1);

	AnalogData data = analog(A16_V11_ANALOG, 1.0f);
	CHECK_NEAR(data.current, 5.0);  // whole amps
	CHECK_NEAR(*data.remaining_ah, 49.0);
	CHECK_NEAR(*data.design_ah, 100.0);
	StatusData state = status(A16_V11_STATUS);
	CHECK(state.battery_mode == 1 && state.charge_mosfet() && state.discharge_mosfet());
	CHECK(*state.balancing == 0);
	CHECK_TEXT(protections_text(state), "none");

	data = analog(A16_V13_ANALOG, 1.0f);
	CHECK_NEAR(data.current, 0.0);
	CHECK_NEAR(*data.design_ah, 50.0);
}

static void test_4_cells() {
	// [Q] captured, 314 Ah
	AnalogData data =
		analog("7E000103008C0020040CDE0CDD0CDF0CDA040B650B700B5A0B5A40000525072A0C4400050C44003A4B220D");
	CHECK(data.cell_voltages.size() == 4 && data.cell_temperatures.size() == 2);
	CHECK_NEAR(*data.remaining_ah, 183.4);
	CHECK(*data.soc == 58);
	StatusData state = status("7e000103008d00180400000000040000000000000000000006010000180000001f910d");
	CHECK(state.charge_mosfet() && state.discharge_mosfet());
	CHECK(state.balancing.has_value() && *state.balancing == 0);

	// [S] captured, discharging
	data = analog("7E000103008C0020040CF10CEF0CF20CEC040B6A0B860B790B75C024052C00CD0130008903E80043BEE30D");
	CHECK_NEAR(data.current, -3.6);
	CHECK(status("7E000103008D0018040000000004000000000000000200000E09000018000000C1120D").battery_mode == 2);

	// [A] captured, both MOSFETs reported off
	state = status("7e010103008d0018040000000004000000000000000000000007000018000000f5e60d");
	CHECK(!state.charge_mosfet() && !state.discharge_mosfet());
}

static void test_extension() {
	// Built from a captured reply plus the documented layout of the longer one.
	Frame frame = one(A16_V00_ANALOG);
	auto payload = frame.payload;
	append16(payload, 98);                       // state of health
	append16(payload, 0), append16(payload, 12345);  // cumulative, 0.1 Ah
	append16(payload, 0), append16(payload, 640);    // remaining minutes
	append16(payload, 30);                       // minutes until sleep
	append16(payload, 7);                        // protection count
	append16(payload, 0);                        // emergency time
	append16(payload, 0x4000 | 25);              // balance current
	AnalogData data;
	CHECK(parse_analog(payload, 0.1f, data));
	CHECK(data.has_extension && *data.soh == 98 && *data.remaining_minutes == 640 && *data.protection_count == 7);
	CHECK_NEAR(*data.cumulative_ah, 1234.5);
	CHECK_NEAR(*data.balance_current, 2.5);

	// Every shorter length stays in bounds and only drops the fields that are cut.
	for (size_t len = 0; len <= payload.size(); len++) {
		std::vector<uint8_t> cut(payload.begin(), payload.begin() + len);
		bool ok = parse_analog(cut, 0.1f, data);
		check(ok == (len >= 50), "minimum analog length", __LINE__);
		if (ok) {
			check(data.balance_current.has_value() == (len >= payload.size()), "cut field", __LINE__);
		}
		StatusData state;
		parse_status(cut, state);
		ProductData product;
		parse_product(cut, product);
		parse_temp_limits(cut);
		parse_cell_settings(cut);
		parse_protection_limits(cut);
	}
}

static void test_status_flags() {
	// Recorded from a 48 V rack pack while its active balancer worked: cell 9 was high and cell 6 low.
	StatusData balancing;
	CHECK(parse_status(hex("10000000000000000000000000000000000600000000000000000000000006de00000000002001"), balancing));
	CHECK_TEXT(balancing_text(balancing), "6, 9");

	Frame frame = one(A16_V00_STATUS);
	auto payload = frame.payload;
	const size_t base = 16 + 6;
	payload[base + 6] = 0x81;
	payload[base + 7] = 0x10;
	payload[base + 8] = 0x04;
	payload[base + 10] = 0x12;
	payload[base + 13] = 0x01;
	payload[base + 14] = 0x40;
	payload[base + 15] = 0x05;  // cells 1 and 3
	payload[base + 16] = 0x80;  // cell 16
	StatusData state;
	CHECK(parse_status(payload, state));
	CHECK_TEXT(protections_text(state), "cell overvoltage, charge voltage high, MOSFET overtemperature");
	CHECK_TEXT(faults_text(state), "discharge MOSFET, cell voltage sensing");
	CHECK_TEXT(warnings_text(state), "cell overvoltage, MOSFET overtemperature");
	CHECK_TEXT(balancing_text(state), "1, 3, 16");
	CHECK(!state.charge_mosfet() && state.discharge_mosfet());
	CHECK(state.cell_balancing(15) && !state.cell_balancing(14));

	// Without the bitmask the flags are unknown, not off.
	payload.resize(base + 15);
	CHECK(parse_status(payload, state));
	CHECK(!state.balancing.has_value());
}

static void test_limits() {
	// [B] captured from a 12 V 314 Ah battery
	auto temps = parse_temp_limits(hex("0cd00d660bd60c9e0c9e0b720aaa0adc0a460abe0b0e0adc0d020d980c3a0cd00cd00b72"
	                                   "09e20a46091a0a140b0e0a140e600e920d020e2e0e2e0b72"));
	CHECK(temps.size() == 10);
	CHECK_NEAR(limit(temps, LIMIT_CHARGE_HIGH_TEMP), 55);
	CHECK_NEAR(limit(temps, LIMIT_CHARGE_HIGH_TEMP_RECOVERY), 50);
	CHECK_NEAR(limit(temps, LIMIT_CHARGE_LOW_TEMP), 0);
	CHECK_NEAR(limit(temps, LIMIT_CHARGE_LOW_TEMP_RECOVERY), 2);
	CHECK_NEAR(limit(temps, LIMIT_DISCHARGE_HIGH_TEMP), 60);
	CHECK_NEAR(limit(temps, LIMIT_DISCHARGE_LOW_TEMP), -20);
	CHECK_NEAR(limit(temps, LIMIT_MOS_HIGH_TEMP), 95);
	CHECK_NEAR(limit(temps, LIMIT_MOS_HIGH_TEMP_RECOVERY), 90);

	auto protection = parse_protection_limits(
		hex("0e420f3c0bb80d160f3c0bb80a640009c40dac07d00b86119407d00a640005b4061804b0053c061804b00a640003e8057803200"
	        "49c057803200a640003e8083403e84834538840320c6400c834d388c06464c800c9c4e710c0960ac800"));
	CHECK(protection.size() == 11);
	CHECK_NEAR(limit(protection, LIMIT_CELL_OVERVOLTAGE), 3.65);
	CHECK_NEAR(limit(protection, LIMIT_CELL_OVERVOLTAGE_RECOVERY), 3.35);
	CHECK_NEAR(limit(protection, LIMIT_CELL_UNDERVOLTAGE), 2.5);
	CHECK_NEAR(limit(protection, LIMIT_CELL_UNDERVOLTAGE_RECOVERY), 2.95);
	CHECK_NEAR(limit(protection, LIMIT_PACK_OVERVOLTAGE), 14.6);
	CHECK_NEAR(limit(protection, LIMIT_PACK_UNDERVOLTAGE), 10.0);
	CHECK_NEAR(limit(protection, LIMIT_CHARGE_CURRENT), 210);
	CHECK_NEAR(limit(protection, LIMIT_DISCHARGE_CURRENT), 210);
	CHECK_NEAR(limit(protection, LIMIT_DISCHARGE_CURRENT_2), 250);

	auto cells = hex("020c4417700000004d006400000c800dac0af00d480f3c0c80001e01f4000f001eea60000540004bb84032");
	auto settings = parse_cell_settings(cells);
	CHECK(settings.size() == 3);
	CHECK_NEAR(limit(settings, LIMIT_BALANCE_START_VOLTAGE), 3.4);
	CHECK_NEAR(limit(settings, LIMIT_BALANCE_START_DIFF), 30);
	CHECK_NEAR(limit(settings, LIMIT_SLEEP_TIMEOUT), 30);
	// Shifted by a byte, nothing is reported rather than nonsense.
	cells.insert(cells.begin(), 0);
	CHECK(parse_cell_settings(cells).empty());
}

static void test_product_forms() {
	ProductData product;
	std::vector<uint8_t> payload(112, 0);
	const std::string parts[] = {" FW 1 ", "Maker", "SN\x01\xff" "42", "HW-22"};
	for (int i = 0; i < 4; i++) {
		std::copy(parts[i].begin(), parts[i].end(), payload.begin() + i * 20);
	}
	CHECK(parse_product(payload, product));
	CHECK_TEXT(product.firmware, "FW 1");
	CHECK_TEXT(product.manufacturer, "Maker");
	CHECK_TEXT(product.serial, "SN42");  // only printable characters get through
	CHECK_TEXT(product.hardware, "HW-22");
	payload.resize(59);
	CHECK(!parse_product(payload, product));
}

static void test_hide_text() {
	std::vector<uint8_t> payload = {0x01, 'A', 'B', '1', '2', '3', '4', '5', '6', 0x00, 'W', 'C', 0x0D};
	CHECK(hide_text(payload));
	CHECK_TEXT(to_hex(payload.data(), payload.size()), "010000000000000000005743" "0D");
	CHECK(!hide_text(payload));
	payload.assign(8, '7');
	CHECK(hide_text(payload));
	payload.clear();
	CHECK(!hide_text(payload));
}

int main() {
	test_requests();
	test_hide_text();
	test_frames();
	test_16_cells();
	test_firmware_1x();
	test_4_cells();
	test_extension();
	test_status_flags();
	test_limits();
	test_product_forms();
	printf("%s\n", failures == 0 ? "all tests passed" : "tests failed");
	return failures == 0 ? 0 : 1;
}

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dgxi_protocol.h"
#include "snapshot.h"

namespace dgxi {

using Bytes = std::vector<uint8_t>;

// Snapshot -> DGXI_MSG_METRICS payload (always <= DGXI_MAX_PAYLOAD).
Bytes encode_metrics(const Snapshot& s, uint16_t interval_ms);
Bytes encode_hello(uint16_t interval_ms, uint32_t host_version, const std::string& hostname);
Bytes encode_config(const dgxi_config_t& cfg);

// Wraps a payload into a complete wire frame (COBS + 0x00).
Bytes encode_frame(uint8_t type, uint16_t seq, const Bytes& payload);

struct DeviceInfo {
    uint16_t proto_version = 0;
    uint8_t board_type = DGXI_BOARD_UNKNOWN;
    uint8_t hw_revision = 0;
    uint16_t width = 0, height = 0;
    uint32_t fw_version = 0;
    uint32_t caps = 0;
    uint16_t max_payload = 0;
    std::string serial, name;
};
bool decode_device_info(const uint8_t* p, size_t len, DeviceInfo& out);
std::string board_type_name(uint8_t t);
std::string version_string(uint32_t v);  // 0x00MMmmpp -> "M.m.p"

// "NVIDIA GeForce RTX 4090" -> "RTX 4090", "NVIDIA GB10" -> "GB10"
std::string short_gpu_name(const std::string& name);

// wire-unit conversions (exposed for tests)
uint16_t to_util(double frac);         // 0..1 -> 0..10000
int16_t to_temp_dc(double c);          // degC -> 0.1 degC
uint16_t to_deci(double v);            // W -> 0.1 W, saturating
uint32_t to_mib(uint64_t bytes);
uint32_t to_kib(double bytes_per_s);

}  // namespace dgxi

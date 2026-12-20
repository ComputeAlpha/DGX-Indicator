#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dgxi_protocol.h"

namespace dgxi {

struct Config {
    uint16_t interval_ms = 500;

    // Device selection: explicit paths, or auto-discovery by USB descriptor.
    std::vector<std::string> devices;  // empty = auto
    std::string match_product = DGXI_USB_PRODUCT_MATCH;
    std::vector<std::string> match_usb_ids;
    bool require_handshake = false;  // only stream to devices that answered HELLO

    // Sent to the device as SET_CONFIG (0xFF = leave device default).
    uint8_t brightness = 0xFF;
    uint8_t display_mode = DGXI_MODE_KEEP;
    uint8_t rotation = 0xFF;
    uint16_t host_timeout_ms = 0;

    // Collectors
    std::vector<std::string> disks;  // empty = auto
    bool gpu_nvml = true;
    bool gpu_amdgpu = true;
    std::string cpu_temp_path;
    bool send_hostname = true;

    std::string log_level = "info";
};

// Parses "key = value" lines ('#' comments). Unknown keys and bad values are
// reported in errors but do not abort parsing.
bool load_config_file(const std::string& path, Config& cfg, std::vector<std::string>& errors);
bool apply_config_kv(Config& cfg, const std::string& key, const std::string& value, std::string& err);
bool has_device_config(const Config& cfg);

}  // namespace dgxi

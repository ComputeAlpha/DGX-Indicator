#include "config.h"

#include <cstdlib>

#include "util.h"

namespace dgxi {

namespace {

bool parse_uint(const std::string& v, unsigned long lo, unsigned long hi, unsigned long& out) {
    if (v.empty()) return false;
    char* end = nullptr;
    unsigned long x = std::strtoul(v.c_str(), &end, 0);
    if (*end || x < lo || x > hi) return false;
    out = x;
    return true;
}

bool parse_bool(const std::string& v, bool& out) {
    auto l = to_lower(v);
    if (l == "1" || l == "true" || l == "yes" || l == "on") out = true;
    else if (l == "0" || l == "false" || l == "no" || l == "off") out = false;
    else return false;
    return true;
}

std::vector<std::string> parse_list(const std::string& v) {
    std::vector<std::string> out;
    for (auto& s : split(v, ',')) {
        if (!s.empty()) out.push_back(s);
    }
    return out;
}

}  // namespace

bool apply_config_kv(Config& c, const std::string& key, const std::string& value, std::string& err) {
    unsigned long n = 0;
    const std::string v = trim(value);
    const std::string lv = to_lower(v);
    if (key == "interval_ms") {
        if (!parse_uint(v, 50, 10000, n)) return err = "interval_ms must be 50..10000", false;
        c.interval_ms = static_cast<uint16_t>(n);
    } else if (key == "devices") {
        c.devices = (lv == "auto" || v.empty()) ? std::vector<std::string>{} : parse_list(v);
    } else if (key == "match_product") {
        c.match_product = v;
    } else if (key == "match_usb_ids") {
        c.match_usb_ids = parse_list(lv);
    } else if (key == "require_handshake") {
        if (!parse_bool(v, c.require_handshake)) return err = "require_handshake must be true/false", false;
    } else if (key == "brightness") {
        if (v.empty() || lv == "default") c.brightness = 0xFF;
        else if (!parse_uint(v, 0, 254, n)) return err = "brightness must be 0..254 or 'default'", false;
        else c.brightness = static_cast<uint8_t>(n);
    } else if (key == "display_mode") {
        if (lv.empty() || lv == "default") c.display_mode = DGXI_MODE_KEEP;
        else if (lv == "auto") c.display_mode = DGXI_MODE_AUTO;
        else if (lv == "bars") c.display_mode = DGXI_MODE_BARS;
        else if (lv == "text") c.display_mode = DGXI_MODE_TEXT;
        else return err = "display_mode must be auto|bars|text|default", false;
    } else if (key == "rotate") {
        if (v.empty() || lv == "default") c.rotation = 0xFF;
        else if (v == "0") c.rotation = 0;
        else if (v == "180") c.rotation = 1;
        else return err = "rotate must be 0|180|default", false;
    } else if (key == "host_timeout_ms") {
        if (!parse_uint(v, 0, 60000, n)) return err = "host_timeout_ms must be 0..60000", false;
        c.host_timeout_ms = static_cast<uint16_t>(n);
    } else if (key == "disks") {
        c.disks = (lv == "auto" || v.empty()) ? std::vector<std::string>{} : parse_list(v);
    } else if (key == "gpu") {
        c.gpu_nvml = c.gpu_amdgpu = false;
        for (const auto& g : parse_list(lv)) {
            if (g == "nvml" || g == "nvidia") c.gpu_nvml = true;
            else if (g == "amdgpu" || g == "amd") c.gpu_amdgpu = true;
            else if (g == "auto") c.gpu_nvml = c.gpu_amdgpu = true;
            else if (g != "none") return err = "gpu must be a list of nvml,amdgpu or auto|none", false;
        }
    } else if (key == "cpu_temp_path") {
        c.cpu_temp_path = v;
    } else if (key == "send_hostname") {
        if (!parse_bool(v, c.send_hostname)) return err = "send_hostname must be true/false", false;
    } else if (key == "log_level") {
        if (lv != "debug" && lv != "info" && lv != "warn" && lv != "error")
            return err = "log_level must be debug|info|warn|error", false;
        c.log_level = lv;
    } else {
        err = "unknown key '" + key + "'";
        return false;
    }
    return true;
}

bool load_config_file(const std::string& path, Config& cfg, std::vector<std::string>& errors) {
    auto s = read_file(path);
    if (!s) return false;
    int lineno = 0;
    for (const auto& raw : split(*s, '\n')) {
        ++lineno;
        std::string line = raw;
        auto hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        line = trim(line);
        if (line.empty()) continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) {
            errors.push_back(path + ":" + std::to_string(lineno) + ": expected key = value");
            continue;
        }
        std::string err;
        if (!apply_config_kv(cfg, trim(line.substr(0, eq)), line.substr(eq + 1), err))
            errors.push_back(path + ":" + std::to_string(lineno) + ": " + err);
    }
    return true;
}

bool has_device_config(const Config& c) {
    return c.brightness != 0xFF || c.display_mode != DGXI_MODE_KEEP || c.rotation != 0xFF ||
           c.host_timeout_ms != 0;
}

}  // namespace dgxi

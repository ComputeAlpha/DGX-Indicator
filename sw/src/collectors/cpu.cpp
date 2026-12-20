#include "cpu.h"

#include <algorithm>
#include <cstdlib>

#include "../log.h"
#include "../util.h"

namespace dgxi {

CpuCollector::CpuCollector(std::string root, std::string temp_override) : root_(std::move(root)) {
    resolve_temp_source(temp_override);
    if (temp_path_.empty()) {
        LOGI("cpu: no temperature sensor found (set cpu_temp_path to override)");
    } else {
        LOGI("cpu: temperature from %s", temp_path_.c_str());
    }
}

bool CpuCollector::parse_times(const std::vector<std::string>& f, Times& t) {
    // cpuX user nice system idle iowait irq softirq steal [guest guest_nice]
    if (f.size() < 5) return false;
    uint64_t v[8] = {0};
    for (size_t i = 1; i < f.size() && i <= 8; ++i) v[i - 1] = std::strtoull(f[i].c_str(), nullptr, 10);
    // guest/guest_nice are already accounted in user/nice: not added.
    t.total = v[0] + v[1] + v[2] + v[3] + v[4] + v[5] + v[6] + v[7];
    t.idle = v[3] + v[4];
    t.iowait = v[4];
    t.valid = true;
    return true;
}

double CpuCollector::busy(const Times& prev, const Times& cur, double* iowait) {
    if (!prev.valid || !cur.valid || cur.total <= prev.total || cur.idle < prev.idle) {
        if (iowait) *iowait = 0.0;
        return 0.0;
    }
    double dt = static_cast<double>(cur.total - prev.total);
    double di = static_cast<double>(cur.idle - prev.idle);
    if (iowait) {
        double dw = cur.iowait >= prev.iowait ? static_cast<double>(cur.iowait - prev.iowait) : 0.0;
        *iowait = std::min(1.0, dw / dt);
    }
    double u = 1.0 - di / dt;
    return u < 0.0 ? 0.0 : (u > 1.0 ? 1.0 : u);
}

void CpuCollector::resolve_temp_source(const std::string& override_path) {
    if (!override_path.empty()) {
        temp_path_ = override_path;
        return;
    }
    const std::string hw = root_ + "/sys/class/hwmon";
    // hwmon drivers in priority order, with the preferred sensor label.
    struct Cand {
        const char* driver;
        const char* label;  // nullptr = temp1_input
    };
    static const Cand cands[] = {
        {"k10temp", "Tctl"},          // AMD Zen
        {"zenpower", "Tdie"},         // AMD Zen (out-of-tree)
        {"coretemp", "Package id 0"}, // Intel
        {"cpu_thermal", nullptr},     // generic ARM
        {"cpu-thermal", nullptr},
    };
    auto hwmons = list_dir(hw);
    for (const auto& c : cands) {
        for (const auto& h : hwmons) {
            const std::string dir = hw + "/" + h;
            auto name = read_line(dir + "/name");
            if (!name || *name != c.driver) continue;
            if (c.label) {
                for (const auto& f : list_dir(dir)) {
                    if (!starts_with(f, "temp") || f.find("_label") == std::string::npos) continue;
                    auto lbl = read_line(dir + "/" + f);
                    if (lbl && *lbl == c.label) {
                        std::string input = dir + "/" + f.substr(0, f.find("_label")) + "_input";
                        if (read_int(input)) {
                            temp_path_ = input;
                            return;
                        }
                    }
                }
            }
            if (read_int(dir + "/temp1_input")) {
                temp_path_ = dir + "/temp1_input";
                return;
            }
        }
    }
    // Thermal zones (ARM SoCs, some servers). acpitz is a last resort.
    const std::string tz = root_ + "/sys/class/thermal";
    static const char* zone_types[] = {"x86_pkg_temp", "cpu-thermal", "cpu_thermal", "CPU-therm",
                                       "soc_thermal",  "soc-thermal", "acpitz"};
    auto zones = list_dir(tz);
    for (const char* want : zone_types) {
        for (const auto& z : zones) {
            if (!starts_with(z, "thermal_zone")) continue;
            auto type = read_line(tz + "/" + z + "/type");
            if (type && *type == want && read_int(tz + "/" + z + "/temp")) {
                temp_path_ = tz + "/" + z + "/temp";
                return;
            }
        }
    }
}

bool CpuCollector::sample(CpuMetrics& out) {
    auto stat = read_file(root_ + "/proc/stat");
    if (!stat) return false;

    Times total;
    std::vector<Times> cores;
    size_t pos = 0;
    while (pos < stat->size()) {
        size_t nl = stat->find('\n', pos);
        if (nl == std::string::npos) nl = stat->size();
        std::string_view line(stat->data() + pos, nl - pos);
        pos = nl + 1;
        if (!starts_with(line, "cpu")) {
            if (!cores.empty() || total.valid) break;  // cpu lines are contiguous at the top
            continue;
        }
        auto f = split_ws(line);
        if (f.empty()) continue;
        if (f[0] == "cpu") {
            parse_times(f, total);
        } else {
            char* end = nullptr;
            long id = std::strtol(f[0].c_str() + 3, &end, 10);
            if (id < 0 || id >= 4096 || (end && *end)) continue;
            if (static_cast<size_t>(id) >= cores.size()) cores.resize(static_cast<size_t>(id) + 1);
            parse_times(f, cores[static_cast<size_t>(id)]);
        }
    }

    out.util = busy(prev_total_, total, &out.iowait);
    out.cores.assign(cores.size(), std::nullopt);
    for (size_t i = 0; i < cores.size(); ++i) {
        if (!cores[i].valid) continue;
        out.cores[i] = i < prev_cores_.size() ? busy(prev_cores_[i], cores[i]) : 0.0;
    }
    prev_total_ = total;
    prev_cores_ = std::move(cores);

    // temperature
    out.temp_c.reset();
    if (!temp_path_.empty()) {
        if (auto v = read_int(temp_path_)) out.temp_c = static_cast<double>(*v) / 1000.0;
    }

    // average current frequency (kHz in sysfs)
    out.freq_mhz.reset();
    double sum = 0.0;
    int n = 0;
    for (size_t i = 0; i < out.cores.size(); ++i) {
        if (!out.cores[i]) continue;
        auto v = read_int(root_ + "/sys/devices/system/cpu/cpu" + std::to_string(i) +
                          "/cpufreq/scaling_cur_freq");
        if (v && *v > 0) {
            sum += static_cast<double>(*v) / 1000.0;
            ++n;
        }
    }
    if (n) out.freq_mhz = sum / n;

    out.load1 = 0.0;
    if (auto la = read_line(root_ + "/proc/loadavg")) {
        out.load1 = std::strtod(la->c_str(), nullptr);
    }
    return true;
}

}  // namespace dgxi

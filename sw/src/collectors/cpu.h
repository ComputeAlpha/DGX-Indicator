#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../snapshot.h"

namespace dgxi {

// /proc/stat (+ hwmon / thermal zones / cpufreq) based CPU collector.
class CpuCollector {
public:
    // root: filesystem prefix ("" in production, a fixture dir in tests).
    // temp_override: explicit temperature file (millidegree C), "" = auto.
    explicit CpuCollector(std::string root = "", std::string temp_override = "");

    // Fills out; returns false if /proc/stat could not be read.
    bool sample(CpuMetrics& out);

    const std::string& temp_source() const { return temp_path_; }

private:
    struct Times {
        uint64_t total = 0, idle = 0, iowait = 0;
        bool valid = false;
    };
    static bool parse_times(const std::vector<std::string>& f, Times& t);
    static double busy(const Times& prev, const Times& cur, double* iowait = nullptr);
    void resolve_temp_source(const std::string& override_path);

    std::string root_;
    std::string temp_path_;
    Times prev_total_;
    std::vector<Times> prev_cores_;
};

}  // namespace dgxi

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "collectors/cpu.h"
#include "collectors/disk.h"
#include "collectors/gpu.h"
#include "collectors/memory.h"
#include "snapshot.h"

namespace dgxi {

struct CollectorOptions {
    std::string root;  // "" = live system
    std::string cpu_temp_path;
    std::vector<std::string> disks;  // empty = auto
    bool nvml = true;
    bool amdgpu = true;
};

// Owns all collectors and produces one Snapshot per tick.
class Collector {
public:
    explicit Collector(const CollectorOptions& opt);
    Snapshot sample(uint64_t now_ms);

private:
    CpuCollector cpu_;
    MemoryCollector mem_;
    DiskCollector disk_;
    GpuCollector gpu_;
    uint64_t start_ms_ = 0;
    bool first_ = true;
};

}  // namespace dgxi

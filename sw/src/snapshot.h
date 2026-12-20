// Host-side metrics model. Collectors fill it; serializer.cpp turns it into a
// DGXI_MSG_METRICS payload. Physical units here; wire units in dgxi_protocol.h.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dgxi {

struct CpuMetrics {
    double util = 0.0;   // 0..1, all logical CPUs
    double iowait = 0.0; // 0..1
    std::vector<std::optional<double>> cores;  // 0..1 per logical CPU id, nullopt = offline
    std::optional<double> temp_c;
    std::optional<double> freq_mhz;  // average over CPUs reporting cpufreq
    double load1 = 0.0;
};

struct MemoryMetrics {
    uint64_t total_bytes = 0;
    uint64_t used_bytes = 0;  // total - available
    uint64_t swap_total_bytes = 0;
    uint64_t swap_used_bytes = 0;
};

struct DiskMetrics {
    std::string name;  // kernel name, e.g. nvme0n1
    double busy = 0.0; // 0..1
    double read_bps = 0.0;
    double write_bps = 0.0;
    // Sum over mounted filesystems that live on this disk; nullopt if none.
    std::optional<uint64_t> space_total_bytes;
    std::optional<uint64_t> space_used_bytes;
};

enum class GpuVendor : uint8_t { Unknown = 0, Nvidia = 1, Amd = 2 };

struct GpuMetrics {
    GpuVendor vendor = GpuVendor::Unknown;
    std::string name;
    double util = 0.0;  // 0..1
    bool mem_unified = false;  // shares system RAM (DGX Spark GB10)
    std::optional<uint64_t> mem_total_bytes;
    std::optional<uint64_t> mem_used_bytes;
    std::optional<double> temp_c;
    std::optional<double> power_w;
    std::optional<double> power_limit_w;
};

struct Snapshot {
    uint32_t host_uptime_ms = 0;
    bool first_sample = true;  // rates/utilisation not meaningful yet
    CpuMetrics cpu;
    MemoryMetrics mem;
    std::vector<DiskMetrics> disks;
    std::vector<GpuMetrics> gpus;
};

}  // namespace dgxi

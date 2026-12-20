#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../snapshot.h"

namespace dgxi {

// NVIDIA GPUs via NVML, loaded at runtime with dlopen("libnvidia-ml.so.1"):
// no build-time dependency on CUDA/driver, harmless on machines without one.
// Retries initialisation periodically (driver may load after the daemon).
class NvmlBackend {
public:
    NvmlBackend();
    ~NvmlBackend();
    NvmlBackend(const NvmlBackend&) = delete;
    NvmlBackend& operator=(const NvmlBackend&) = delete;

    void sample(std::vector<GpuMetrics>& out, uint64_t now_ms);

private:
    struct Api;
    bool init(uint64_t now_ms);
    void shutdown();
    std::unique_ptr<Api> api_;
    bool ready_ = false;
    uint64_t retry_ms_ = 0;
    bool warned_ = false;
};

// AMD GPUs via amdgpu sysfs (/sys/class/drm/cardN/device).
class AmdgpuBackend {
public:
    explicit AmdgpuBackend(std::string root = "") : root_(std::move(root)) {}
    void sample(std::vector<GpuMetrics>& out);

private:
    std::string root_;
};

class GpuCollector {
public:
    GpuCollector(bool nvml, bool amdgpu, std::string root = "", size_t max_gpus = 8);
    void sample(std::vector<GpuMetrics>& out, uint64_t now_ms);

private:
    std::unique_ptr<NvmlBackend> nvml_;
    std::unique_ptr<AmdgpuBackend> amd_;
    size_t max_gpus_;
};

}  // namespace dgxi

#include "gpu.h"

#include <dlfcn.h>

#include <algorithm>
#include <cctype>
#include <type_traits>

#include "../log.h"
#include "../util.h"

namespace dgxi {

// ---------------------------------------------------------------------------
// Minimal NVML ABI (from nvml.h, stable across driver versions)
// ---------------------------------------------------------------------------
namespace nvml {
using Return = int;
using Device = struct nvmlDevice_st*;
constexpr Return SUCCESS = 0;
constexpr Return ERROR_NOT_SUPPORTED = 3;
constexpr Return ERROR_GPU_IS_LOST = 15;
constexpr int TEMPERATURE_GPU = 0;
struct Utilization {
    unsigned int gpu;
    unsigned int memory;
};
struct Memory {
    unsigned long long total, free, used;
};
}  // namespace nvml

struct NvmlBackend::Api {
    void* lib = nullptr;
    nvml::Return (*Init)() = nullptr;
    nvml::Return (*Shutdown)() = nullptr;
    const char* (*ErrorString)(nvml::Return) = nullptr;
    nvml::Return (*GetCount)(unsigned int*) = nullptr;
    nvml::Return (*GetHandleByIndex)(unsigned int, nvml::Device*) = nullptr;
    nvml::Return (*GetName)(nvml::Device, char*, unsigned int) = nullptr;
    nvml::Return (*GetUtilizationRates)(nvml::Device, nvml::Utilization*) = nullptr;
    nvml::Return (*GetMemoryInfo)(nvml::Device, nvml::Memory*) = nullptr;
    nvml::Return (*GetTemperature)(nvml::Device, int, unsigned int*) = nullptr;
    nvml::Return (*GetPowerUsage)(nvml::Device, unsigned int*) = nullptr;
    nvml::Return (*GetEnforcedPowerLimit)(nvml::Device, unsigned int*) = nullptr;

    const char* err(nvml::Return r) const { return ErrorString ? ErrorString(r) : "?"; }

    bool load() {
        lib = ::dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return false;
        auto sym = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(::dlsym(lib, name));
            return fn != nullptr;
        };
        bool ok = sym(Init, "nvmlInit_v2") && sym(Shutdown, "nvmlShutdown") &&
                  sym(GetCount, "nvmlDeviceGetCount_v2") &&
                  sym(GetHandleByIndex, "nvmlDeviceGetHandleByIndex_v2") &&
                  sym(GetUtilizationRates, "nvmlDeviceGetUtilizationRates");
        // optional
        sym(ErrorString, "nvmlErrorString");
        sym(GetName, "nvmlDeviceGetName");
        sym(GetMemoryInfo, "nvmlDeviceGetMemoryInfo");
        sym(GetTemperature, "nvmlDeviceGetTemperature");
        sym(GetPowerUsage, "nvmlDeviceGetPowerUsage");
        sym(GetEnforcedPowerLimit, "nvmlDeviceGetEnforcedPowerLimit");
        if (!ok) {
            ::dlclose(lib);
            lib = nullptr;
        }
        return ok;
    }
    ~Api() {
        if (lib) ::dlclose(lib);
    }
};

NvmlBackend::NvmlBackend() = default;
NvmlBackend::~NvmlBackend() { shutdown(); }

bool NvmlBackend::init(uint64_t now_ms) {
    if (ready_) return true;
    if (retry_ms_ && now_ms < retry_ms_) return false;
    retry_ms_ = now_ms + 30000;  // retry every 30 s (driver loaded late, GPU reset, ...)
    if (!api_) {
        auto a = std::make_unique<Api>();
        if (!a->load()) {
            if (!warned_) LOGI("gpu: NVML (libnvidia-ml.so.1) not available, NVIDIA GPUs disabled");
            warned_ = true;
            return false;
        }
        api_ = std::move(a);
    }
    nvml::Return r = api_->Init();
    if (r != nvml::SUCCESS) {
        if (!warned_) LOGW("gpu: nvmlInit failed: %s", api_->err(r));
        warned_ = true;
        return false;
    }
    unsigned int n = 0;
    api_->GetCount(&n);
    LOGI("gpu: NVML ready, %u NVIDIA GPU(s)", n);
    ready_ = true;
    warned_ = false;
    return true;
}

void NvmlBackend::shutdown() {
    if (ready_ && api_) api_->Shutdown();
    ready_ = false;
}

void NvmlBackend::sample(std::vector<GpuMetrics>& out, uint64_t now_ms) {
    if (!init(now_ms)) return;
    unsigned int count = 0;
    nvml::Return r = api_->GetCount(&count);
    if (r != nvml::SUCCESS) {
        LOGW("gpu: nvmlDeviceGetCount failed: %s, re-initialising", api_->err(r));
        shutdown();
        return;
    }
    for (unsigned int i = 0; i < count; ++i) {
        nvml::Device dev = nullptr;
        if (api_->GetHandleByIndex(i, &dev) != nvml::SUCCESS) continue;
        GpuMetrics g;
        g.vendor = GpuVendor::Nvidia;
        if (api_->GetName) {
            char name[96] = {0};
            if (api_->GetName(dev, name, sizeof name) == nvml::SUCCESS) g.name = name;
        }
        nvml::Utilization u{};
        r = api_->GetUtilizationRates(dev, &u);
        if (r == nvml::ERROR_GPU_IS_LOST) {
            LOGW("gpu: GPU %u lost, re-initialising NVML", i);
            shutdown();
            out.clear();
            return;
        }
        if (r == nvml::SUCCESS) g.util = std::min(100u, u.gpu) / 100.0;

        if (api_->GetMemoryInfo) {
            nvml::Memory m{};
            r = api_->GetMemoryInfo(dev, &m);
            if (r == nvml::SUCCESS && m.total > 0) {
                g.mem_total_bytes = m.total;
                g.mem_used_bytes = m.used;
            } else if (r == nvml::ERROR_NOT_SUPPORTED) {
                // Integrated GPU sharing system memory (DGX Spark GB10 reports
                // "Not Supported"). Filled from system memory by the caller.
                g.mem_unified = true;
            }
        }
        unsigned int v = 0;
        if (api_->GetTemperature && api_->GetTemperature(dev, nvml::TEMPERATURE_GPU, &v) == nvml::SUCCESS)
            g.temp_c = v;
        if (api_->GetPowerUsage && api_->GetPowerUsage(dev, &v) == nvml::SUCCESS) g.power_w = v / 1000.0;
        if (api_->GetEnforcedPowerLimit && api_->GetEnforcedPowerLimit(dev, &v) == nvml::SUCCESS)
            g.power_limit_w = v / 1000.0;
        out.push_back(std::move(g));
    }
}

// ---------------------------------------------------------------------------
// AMD (amdgpu sysfs)
// ---------------------------------------------------------------------------
void AmdgpuBackend::sample(std::vector<GpuMetrics>& out) {
    const std::string drm = root_ + "/sys/class/drm";
    for (const auto& card : list_dir(drm)) {
        if (!starts_with(card, "card") || card.size() == 4) continue;
        bool digits = true;
        for (size_t i = 4; i < card.size(); ++i) digits &= std::isdigit(static_cast<unsigned char>(card[i])) != 0;
        if (!digits) continue;  // connectors like card0-DP-1
        const std::string dev = drm + "/" + card + "/device";
        auto vendor = read_line(dev + "/vendor");
        if (!vendor || *vendor != "0x1002") continue;
        auto busy = read_int(dev + "/gpu_busy_percent");
        if (!busy) continue;  // not an amdgpu-driven GPU
        GpuMetrics g;
        g.vendor = GpuVendor::Amd;
        g.name = read_line(dev + "/product_name").value_or("AMD Radeon");
        if (g.name.empty()) g.name = "AMD Radeon";
        g.util = std::min<int64_t>(100, std::max<int64_t>(0, *busy)) / 100.0;
        auto vt = read_int(dev + "/mem_info_vram_total");
        auto vu = read_int(dev + "/mem_info_vram_used");
        if (vt && vu && *vt > 0) {
            g.mem_total_bytes = static_cast<uint64_t>(*vt);
            g.mem_used_bytes = static_cast<uint64_t>(*vu);
        }
        for (const auto& h : list_dir(dev + "/hwmon")) {
            const std::string hd = dev + "/hwmon/" + h;
            if (auto t = read_int(hd + "/temp1_input")) g.temp_c = *t / 1000.0;
            auto p = read_int(hd + "/power1_average");
            if (!p) p = read_int(hd + "/power1_input");
            if (p) g.power_w = *p / 1e6;
            if (auto c = read_int(hd + "/power1_cap")) g.power_limit_w = *c / 1e6;
            break;
        }
        out.push_back(std::move(g));
    }
}

// ---------------------------------------------------------------------------
GpuCollector::GpuCollector(bool nvml, bool amdgpu, std::string root, size_t max_gpus) : max_gpus_(max_gpus) {
    if (nvml) nvml_ = std::make_unique<NvmlBackend>();
    if (amdgpu) amd_ = std::make_unique<AmdgpuBackend>(std::move(root));
}

void GpuCollector::sample(std::vector<GpuMetrics>& out, uint64_t now_ms) {
    out.clear();
    if (nvml_) nvml_->sample(out, now_ms);
    if (amd_) amd_->sample(out);
    if (out.size() > max_gpus_) out.resize(max_gpus_);
}

}  // namespace dgxi

#include "collector.h"

#include "dgxi_protocol.h"

namespace dgxi {

Collector::Collector(const CollectorOptions& opt)
    : cpu_(opt.root, opt.cpu_temp_path),
      mem_(opt.root),
      disk_(opt.root, opt.disks, DGXI_MAX_DISKS),
      gpu_(opt.nvml, opt.amdgpu, opt.root, DGXI_MAX_GPUS) {}

Snapshot Collector::sample(uint64_t now_ms) {
    if (start_ms_ == 0) start_ms_ = now_ms;
    Snapshot s;
    s.host_uptime_ms = static_cast<uint32_t>(now_ms - start_ms_);
    s.first_sample = first_;
    first_ = false;
    cpu_.sample(s.cpu);
    mem_.sample(s.mem);
    disk_.sample(s.disks, now_ms);
    gpu_.sample(s.gpus, now_ms);
    for (auto& g : s.gpus) {
        if (g.mem_unified && !g.mem_total_bytes) {
            g.mem_total_bytes = s.mem.total_bytes;
            g.mem_used_bytes = s.mem.used_bytes;
        }
    }
    return s;
}

}  // namespace dgxi

#include "serializer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "dgxi_codec.h"

namespace dgxi {

namespace {

class Writer {
public:
    explicit Writer(Bytes& b) : b_(b) {}
    void u8(uint8_t v) { b_.push_back(v); }
    void u16(uint16_t v) {
        u8(static_cast<uint8_t>(v));
        u8(static_cast<uint8_t>(v >> 8));
    }
    void i16(int16_t v) { u16(static_cast<uint16_t>(v)); }
    void u32(uint32_t v) {
        u16(static_cast<uint16_t>(v));
        u16(static_cast<uint16_t>(v >> 16));
    }
    void str(const std::string& s, size_t n) {
        for (size_t i = 0; i < n; ++i) u8(i < s.size() ? static_cast<uint8_t>(s[i]) : 0);
    }
    size_t pos() const { return b_.size(); }
    void patch_u16(size_t at, uint16_t v) {
        b_[at] = static_cast<uint8_t>(v);
        b_[at + 1] = static_cast<uint8_t>(v >> 8);
    }

    // Section helper: writes the header, returns position of the len field.
    size_t begin_section(uint8_t id, uint8_t index) {
        u8(id);
        u8(index);
        size_t at = pos();
        u16(0);
        return at;
    }
    void end_section(size_t len_at) { patch_u16(len_at, static_cast<uint16_t>(pos() - len_at - 2)); }

private:
    Bytes& b_;
};

uint16_t pct_u16_or_na(const std::optional<uint64_t>& used, const std::optional<uint64_t>& total) {
    if (!used || !total || *total == 0) return DGXI_NA_U16;
    return to_util(static_cast<double>(*used) / static_cast<double>(*total));
}

}  // namespace

uint16_t to_util(double frac) {
    if (!std::isfinite(frac) || frac <= 0.0) return 0;
    if (frac >= 1.0) return DGXI_UTIL_SCALE;
    return static_cast<uint16_t>(std::lround(frac * DGXI_UTIL_SCALE));
}

int16_t to_temp_dc(double c) {
    if (!std::isfinite(c)) return DGXI_NA_I16;
    double v = std::round(c * 10.0);
    return static_cast<int16_t>(std::clamp(v, -32767.0, 32767.0));
}

uint16_t to_deci(double v) {
    if (!std::isfinite(v) || v <= 0.0) return 0;
    return static_cast<uint16_t>(std::min(65534.0, std::round(v * 10.0)));
}

uint32_t to_mib(uint64_t bytes) {
    return static_cast<uint32_t>(std::min<uint64_t>(bytes >> 20, 0xFFFFFFFEu));
}

uint32_t to_kib(double bps) {
    if (!std::isfinite(bps) || bps <= 0.0) return 0;
    return static_cast<uint32_t>(std::min(4294967294.0, std::round(bps / 1024.0)));
}

std::string short_gpu_name(const std::string& name) {
    std::string n = name;
    for (const char* p : {"NVIDIA ", "GeForce ", "AMD ", "Radeon "}) {
        size_t l = std::strlen(p);
        if (n.compare(0, l, p) == 0 && n.size() > l) n.erase(0, l);
    }
    return n;
}

Bytes encode_metrics(const Snapshot& s, uint16_t interval_ms) {
    Bytes b;
    b.reserve(DGXI_MAX_PAYLOAD);
    Writer w(b);
    const size_t n_disks = std::min<size_t>(s.disks.size(), DGXI_MAX_DISKS);
    const size_t n_gpus = std::min<size_t>(s.gpus.size(), DGXI_MAX_GPUS);
    const size_t n_cores = std::min<size_t>(s.cpu.cores.size(), DGXI_MAX_CPU_CORES);
    const uint8_t sections = static_cast<uint8_t>(2 + (n_cores ? 1 : 0) + n_disks + n_gpus);

    // dgxi_metrics_hdr_t
    w.u32(s.host_uptime_ms);
    w.u16(interval_ms);
    w.u8(sections);
    w.u8(s.first_sample ? DGXI_MFLAG_FIRST_SAMPLE : 0);

    // dgxi_cpu_t
    size_t at = w.begin_section(DGXI_SEC_CPU, 0);
    w.u16(to_util(s.cpu.util));
    w.u16(static_cast<uint16_t>(n_cores));
    w.i16(s.cpu.temp_c ? to_temp_dc(*s.cpu.temp_c) : DGXI_NA_I16);
    w.u16(s.cpu.freq_mhz ? static_cast<uint16_t>(std::min(65534.0, std::round(*s.cpu.freq_mhz)))
                         : DGXI_NA_U16);
    w.u16(static_cast<uint16_t>(std::min(65534.0, std::max(0.0, std::round(s.cpu.load1 * 100.0)))));
    w.u16(to_util(s.cpu.iowait));
    w.end_section(at);

    // per-core uint8 percentages
    if (n_cores) {
        at = w.begin_section(DGXI_SEC_CPU_CORES, 0);
        for (size_t i = 0; i < n_cores; ++i) {
            const auto& c = s.cpu.cores[i];
            w.u8(c ? static_cast<uint8_t>(std::lround(std::clamp(*c, 0.0, 1.0) * 100.0)) : DGXI_NA_U8);
        }
        w.end_section(at);
    }

    // dgxi_memory_t
    at = w.begin_section(DGXI_SEC_MEMORY, 0);
    w.u32(to_mib(s.mem.total_bytes));
    w.u32(to_mib(s.mem.used_bytes));
    w.u32(to_mib(s.mem.swap_total_bytes));
    w.u32(to_mib(s.mem.swap_used_bytes));
    w.u16(s.mem.total_bytes ? to_util(static_cast<double>(s.mem.used_bytes) / s.mem.total_bytes) : 0);
    w.u16(s.mem.swap_total_bytes
              ? to_util(static_cast<double>(s.mem.swap_used_bytes) / s.mem.swap_total_bytes)
              : DGXI_NA_U16);
    w.end_section(at);

    // dgxi_disk_t
    for (size_t i = 0; i < n_disks; ++i) {
        const auto& d = s.disks[i];
        at = w.begin_section(DGXI_SEC_DISK, static_cast<uint8_t>(i));
        w.str(d.name, 12);
        w.u16(to_util(d.busy));
        w.u16(pct_u16_or_na(d.space_used_bytes, d.space_total_bytes));
        w.u32(to_kib(d.read_bps));
        w.u32(to_kib(d.write_bps));
        w.u32(d.space_total_bytes ? static_cast<uint32_t>(std::min<uint64_t>(*d.space_total_bytes >> 30, 0xFFFFFFFEu))
                                  : 0);
        w.end_section(at);
    }

    // dgxi_gpu_t
    for (size_t i = 0; i < n_gpus; ++i) {
        const auto& g = s.gpus[i];
        at = w.begin_section(DGXI_SEC_GPU, static_cast<uint8_t>(i));
        const bool mem_ok = g.mem_total_bytes && g.mem_used_bytes && *g.mem_total_bytes > 0;
        w.u16(to_util(g.util));
        w.u16(pct_u16_or_na(g.mem_used_bytes, g.mem_total_bytes));
        w.u32(mem_ok ? to_mib(*g.mem_total_bytes) : 0);
        w.u32(mem_ok ? to_mib(*g.mem_used_bytes) : 0);
        w.i16(g.temp_c ? to_temp_dc(*g.temp_c) : DGXI_NA_I16);
        w.u16(g.power_w ? to_deci(*g.power_w) : DGXI_NA_U16);
        w.u16(g.power_limit_w ? to_deci(*g.power_limit_w) : DGXI_NA_U16);
        uint8_t f = 0;
        if (g.mem_unified) f |= DGXI_GPUF_MEM_UNIFIED;
        if (mem_ok) f |= DGXI_GPUF_MEM_VALID;
        if (g.temp_c) f |= DGXI_GPUF_TEMP_VALID;
        if (g.power_w) f |= DGXI_GPUF_POWER_VALID;
        w.u8(f);
        w.u8(static_cast<uint8_t>(g.vendor));
        w.str(short_gpu_name(g.name), 16);
        w.end_section(at);
    }
    return b;
}

Bytes encode_hello(uint16_t interval_ms, uint32_t host_version, const std::string& hostname) {
    Bytes b;
    Writer w(b);
    w.u16(DGXI_PROTO_VERSION);
    w.u16(interval_ms);
    w.u32(host_version);
    w.str(hostname, 24);
    return b;
}

Bytes encode_config(const dgxi_config_t& c) {
    Bytes b;
    Writer w(b);
    w.u8(c.brightness);
    w.u8(c.display_mode);
    w.u8(c.rotation);
    w.u8(0);
    w.u16(c.host_timeout_ms);
    w.u16(0);
    return b;
}

Bytes encode_frame(uint8_t type, uint16_t seq, const Bytes& payload) {
    Bytes out(DGXI_MAX_WIRE_FRAME);
    size_t n = dgxi_frame_encode(type, seq, payload.data(), static_cast<uint16_t>(payload.size()),
                                 out.data(), out.size());
    out.resize(n);
    return out;
}

static std::string fixed_str(const uint8_t* p, size_t n) {
    size_t l = 0;
    while (l < n && p[l]) ++l;
    return std::string(reinterpret_cast<const char*>(p), l);
}

bool decode_device_info(const uint8_t* p, size_t len, DeviceInfo& o) {
    // Append-only rule: accept anything containing at least the v1 fields we
    // need (up to `caps`), pad the rest.
    uint8_t buf[sizeof(dgxi_device_info_t)];
    if (len < 16) return false;
    std::memset(buf, 0, sizeof buf);
    std::memcpy(buf, p, std::min(len, sizeof buf));
    o.proto_version = dgxi_rd_u16(&buf[0]);
    o.board_type = buf[2];
    o.hw_revision = buf[3];
    o.width = dgxi_rd_u16(&buf[4]);
    o.height = dgxi_rd_u16(&buf[6]);
    o.fw_version = dgxi_rd_u32(&buf[8]);
    o.caps = dgxi_rd_u32(&buf[12]);
    o.max_payload = dgxi_rd_u16(&buf[16]);
    o.serial = fixed_str(&buf[20], 16);
    o.name = fixed_str(&buf[36], 16);
    return true;
}

std::string board_type_name(uint8_t t) {
    switch (t) {
        case DGXI_BOARD_LITE_25: return "lite-25";
        case DGXI_BOARD_MATRIX_80X8: return "matrix-80x8";
        default: return "unknown";
    }
}

std::string version_string(uint32_t v) {
    return std::to_string((v >> 16) & 0xFF) + "." + std::to_string((v >> 8) & 0xFF) + "." +
           std::to_string(v & 0xFF);
}

}  // namespace dgxi

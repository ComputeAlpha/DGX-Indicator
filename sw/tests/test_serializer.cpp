#include <cstring>

#include "dgxi_codec.h"
#include "fake_device.h"
#include "serializer.h"
#include "test.h"

using namespace dgxi;

static Snapshot sample_snapshot() {
    Snapshot s;
    s.host_uptime_ms = 123456;
    s.first_sample = false;
    s.cpu.util = 0.4321;
    s.cpu.iowait = 0.02;
    s.cpu.cores = {0.10, 0.999, std::nullopt, 0.5};
    s.cpu.temp_c = 55.25;
    s.cpu.freq_mhz = 3456.4;
    s.cpu.load1 = 3.14159;
    s.mem.total_bytes = 128ull << 30;
    s.mem.used_bytes = 32ull << 30;
    s.mem.swap_total_bytes = 0;
    DiskMetrics d;
    d.name = "nvme0n1";
    d.busy = 0.25;
    d.read_bps = 10 * 1024 * 1024;
    d.write_bps = 2048;
    d.space_used_bytes = 500ull << 30;
    d.space_total_bytes = 1000ull << 30;
    s.disks.push_back(d);
    GpuMetrics g;
    g.vendor = GpuVendor::Nvidia;
    g.name = "NVIDIA GB10";
    g.util = 0.875;
    g.mem_unified = true;
    g.mem_total_bytes = 128ull << 30;
    g.mem_used_bytes = 32ull << 30;
    g.temp_c = 61.0;
    s.gpus.push_back(g);
    return s;
}

TEST(unit_conversions) {
    CHECK_EQ(to_util(0.0), 0);
    CHECK_EQ(to_util(-1.0), 0);
    CHECK_EQ(to_util(0.5), 5000);
    CHECK_EQ(to_util(1.2), 10000);
    CHECK_EQ(to_util(0.12345), 1235);
    CHECK_EQ(to_temp_dc(-12.34), -123);
    CHECK_EQ(to_temp_dc(5000.0), 32767);
    CHECK_EQ(to_deci(450.25), 4503);
    CHECK_EQ(to_deci(1e9), 65534);
    CHECK_EQ(to_mib(3ull << 20), 3u);
    CHECK_EQ(to_kib(1536.0), 2u);
    CHECK_STR(short_gpu_name("NVIDIA GeForce RTX 4090"), "RTX 4090");
    CHECK_STR(short_gpu_name("NVIDIA GB10"), "GB10");
    CHECK_STR(short_gpu_name("NVIDIA RTX PRO 6000 Blackwell"), "RTX PRO 6000 Blackwell");
    CHECK_STR(short_gpu_name("NVIDIA"), "NVIDIA");
}

TEST(metrics_roundtrip_through_firmware_decoder) {
    Snapshot s = sample_snapshot();
    Bytes p = encode_metrics(s, 500);
    DecodedMetrics m;
    CHECK(decode_metrics(p.data(), p.size(), m));
    CHECK_EQ(m.hdr.host_uptime_ms, 123456u);
    CHECK_EQ(m.hdr.interval_ms, 500);
    CHECK_EQ(m.hdr.section_count, 5);  // cpu, cores, mem, disk, gpu
    CHECK_EQ(m.hdr.flags, 0);
    CHECK(m.has_cpu);
    CHECK_EQ(m.cpu.util, 4321);
    CHECK_EQ(m.cpu.core_count, 4);
    CHECK_EQ(m.cpu.temp_dc, 553);  // 55.25 rounds half away from zero
    CHECK_EQ(m.cpu.freq_mhz, 3456);
    CHECK_EQ(m.cpu.load1_x100, 314);
    CHECK_EQ(m.cpu.iowait, 200);
    CHECK_EQ(m.cores.size(), size_t{4});
    if (m.cores.size() == 4) {
        CHECK_EQ(m.cores[0], 10);
        CHECK_EQ(m.cores[1], 100);
        CHECK_EQ(m.cores[2], DGXI_NA_U8);
        CHECK_EQ(m.cores[3], 50);
    }
    CHECK(m.has_mem);
    CHECK_EQ(m.mem.total_mib, 131072u);
    CHECK_EQ(m.mem.used_mib, 32768u);
    CHECK_EQ(m.mem.util, 2500);
    CHECK_EQ(m.mem.swap_util, DGXI_NA_U16);
    CHECK_EQ(m.disks.size(), size_t{1});
    if (!m.disks.empty()) {
        CHECK_STR(std::string(m.disks[0].name), "nvme0n1");
        CHECK_EQ(m.disks[0].busy, 2500);
        CHECK_EQ(m.disks[0].space_util, 5000);
        CHECK_EQ(m.disks[0].read_kibps, 10240u);
        CHECK_EQ(m.disks[0].write_kibps, 2u);
        CHECK_EQ(m.disks[0].space_total_gib, 1000u);
    }
    CHECK_EQ(m.gpus.size(), size_t{1});
    if (!m.gpus.empty()) {
        const auto& g = m.gpus[0];
        CHECK_EQ(g.util, 8750);
        CHECK_EQ(g.mem_util, 2500);
        CHECK_EQ(g.flags, DGXI_GPUF_MEM_UNIFIED | DGXI_GPUF_MEM_VALID | DGXI_GPUF_TEMP_VALID);
        CHECK_EQ(g.vendor, DGXI_GPU_VENDOR_NVIDIA);
        CHECK_EQ(g.temp_dc, 610);
        CHECK_EQ(g.power_dw, DGXI_NA_U16);
        CHECK_STR(std::string(g.name, strnlen(g.name, 16)), "GB10");
    }
}

TEST(metrics_respects_caps_and_max_payload) {
    Snapshot s = sample_snapshot();
    s.first_sample = true;
    s.cpu.cores.assign(400, 0.5);
    s.disks.assign(20, s.disks[0]);
    s.disks[0].name = "a-very-long-disk-name";
    s.gpus.assign(20, s.gpus[0]);
    s.gpus[0].name = "NVIDIA Some Extremely Long GPU Product Name";
    Bytes p = encode_metrics(s, 1000);
    CHECK(p.size() <= DGXI_MAX_PAYLOAD);
    DecodedMetrics m;
    CHECK(decode_metrics(p.data(), p.size(), m));
    CHECK_EQ(m.hdr.flags, DGXI_MFLAG_FIRST_SAMPLE);
    CHECK_EQ(m.cpu.core_count, DGXI_MAX_CPU_CORES);
    CHECK_EQ(m.cores.size(), size_t{DGXI_MAX_CPU_CORES});
    CHECK_EQ(m.disks.size(), size_t{DGXI_MAX_DISKS});
    CHECK_EQ(m.gpus.size(), size_t{DGXI_MAX_GPUS});
    CHECK_STR(std::string(m.disks[0].name, strnlen(m.disks[0].name, 12)), "a-very-long-");
    Bytes frame = encode_frame(DGXI_MSG_METRICS, 1, p);
    CHECK(!frame.empty());
}

TEST(metrics_without_optional_data) {
    Snapshot s;
    Bytes p = encode_metrics(s, 250);
    DecodedMetrics m;
    CHECK(decode_metrics(p.data(), p.size(), m));
    CHECK_EQ(m.hdr.section_count, 2);  // cpu + mem
    CHECK_EQ(m.cpu.temp_dc, DGXI_NA_I16);
    CHECK_EQ(m.cpu.freq_mhz, DGXI_NA_U16);
    CHECK(m.gpus.empty());
    CHECK(m.disks.empty());
    CHECK(m.cores.empty());
}

TEST(device_info_decode_tolerates_short_and_long) {
    dgxi_device_info_t di;
    std::memset(&di, 0, sizeof di);
    di.proto_version = 1;
    di.board_type = DGXI_BOARD_MATRIX_80X8;
    di.width = 80;
    di.height = 8;
    di.fw_version = 0x010203;
    std::strncpy(di.name, "Matrix", sizeof di.name);
    std::memset(di.serial, 'A', sizeof di.serial);  // full, not NUL-terminated
    DeviceInfo out;
    CHECK(decode_device_info(reinterpret_cast<uint8_t*>(&di), sizeof di, out));
    CHECK_EQ(out.width, 80);
    CHECK_STR(out.name, "Matrix");
    CHECK_STR(out.serial, std::string(16, 'A'));
    CHECK_STR(version_string(out.fw_version), "1.2.3");
    CHECK_STR(board_type_name(out.board_type), "matrix-80x8");
    uint8_t longer[80] = {0};
    std::memcpy(longer, &di, sizeof di);
    CHECK(decode_device_info(longer, sizeof longer, out));
    CHECK(!decode_device_info(longer, 10, out));
}

TEST(hello_and_config_layout) {
    Bytes h = encode_hello(500, 0x000100, "my-very-long-hostname-that-is-truncated");
    CHECK_EQ(h.size(), sizeof(dgxi_hello_t));
    dgxi_hello_t hello;
    std::memcpy(&hello, h.data(), sizeof hello);
    CHECK_EQ(hello.proto_version, DGXI_PROTO_VERSION);
    CHECK_EQ(hello.interval_ms, 500);
    CHECK_EQ(hello.host_version, 0x000100u);
    CHECK_STR(std::string(hello.hostname, 24), "my-very-long-hostname-th");

    dgxi_config_t c{};
    c.brightness = 100;
    c.display_mode = DGXI_MODE_TEXT;
    c.rotation = 1;
    c.host_timeout_ms = 3000;
    Bytes cb = encode_config(c);
    CHECK_EQ(cb.size(), sizeof(dgxi_config_t));
    dgxi_config_t back;
    std::memcpy(&back, cb.data(), sizeof back);
    CHECK_EQ(back.brightness, 100);
    CHECK_EQ(back.display_mode, DGXI_MODE_TEXT);
    CHECK_EQ(back.rotation, 1);
    CHECK_EQ(back.host_timeout_ms, 3000);
}

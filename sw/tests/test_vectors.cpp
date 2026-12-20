// Golden wire vectors in protocol/vectors/. They pin the byte-exact encoding
// so the firmware can unit-test its decoder against them, and so any change
// of the host encoder that alters the wire format is caught here.
//
// Regenerate (only for an intentional protocol change!):
//   DGXI_REGEN_VECTORS=1 ./dgxi_unit_tests golden
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "dgxi_codec.h"
#include "serializer.h"
#include "test.h"

using namespace dgxi;

namespace {

Snapshot spark_snapshot() {
    // DGX Spark-like: 20 cores, GB10 with unified memory, one NVMe.
    Snapshot s;
    s.host_uptime_ms = 60000;
    s.first_sample = false;
    s.cpu.util = 0.375;
    s.cpu.iowait = 0.01;
    for (int i = 0; i < 20; ++i) s.cpu.cores.push_back((i * 5) / 100.0);
    s.cpu.temp_c = 48.5;
    s.cpu.freq_mhz = 2808;
    s.cpu.load1 = 7.5;
    s.mem.total_bytes = 121ull << 30;  // GB10 exposes ~121 GiB to Linux
    s.mem.used_bytes = 30ull << 30;
    s.mem.swap_total_bytes = 16ull << 30;
    s.mem.swap_used_bytes = 1ull << 30;
    DiskMetrics d;
    d.name = "nvme0n1";
    d.busy = 0.125;
    d.read_bps = 512.0 * 1024;
    d.write_bps = 64.0 * 1024;
    d.space_used_bytes = 1000ull << 30;
    d.space_total_bytes = 3700ull << 30;
    s.disks.push_back(d);
    GpuMetrics g;
    g.vendor = GpuVendor::Nvidia;
    g.name = "NVIDIA GB10";
    g.util = 0.9;
    g.mem_unified = true;
    g.mem_total_bytes = s.mem.total_bytes;
    g.mem_used_bytes = s.mem.used_bytes;
    g.temp_c = 55.0;
    g.power_w = 42.3;
    s.gpus.push_back(g);
    return s;
}

Snapshot workstation_snapshot() {
    // x86 workstation: 16 threads (one offline), two discrete GPUs, two disks.
    Snapshot s;
    s.host_uptime_ms = 4294967000u;  // close to wrap
    s.first_sample = false;
    s.cpu.util = 0.05;
    for (int i = 0; i < 16; ++i) s.cpu.cores.push_back(i == 7 ? std::nullopt : std::optional<double>(0.05));
    s.cpu.temp_c = std::nullopt;
    s.cpu.freq_mhz = std::nullopt;
    s.cpu.load1 = 0.8;
    s.mem.total_bytes = 64ull << 30;
    s.mem.used_bytes = 48ull << 30;
    DiskMetrics a;
    a.name = "nvme0n1";
    a.space_used_bytes = 200ull << 30;
    a.space_total_bytes = 1800ull << 30;
    s.disks.push_back(a);
    DiskMetrics b;
    b.name = "sda";
    b.busy = 1.0;
    b.write_bps = 300.0 * 1024 * 1024;
    s.disks.push_back(b);
    GpuMetrics g0;
    g0.vendor = GpuVendor::Nvidia;
    g0.name = "NVIDIA GeForce RTX 4090";
    g0.util = 1.0;
    g0.mem_total_bytes = 24564ull << 20;
    g0.mem_used_bytes = 20000ull << 20;
    g0.temp_c = 71.0;
    g0.power_w = 412.5;
    g0.power_limit_w = 450.0;
    s.gpus.push_back(g0);
    GpuMetrics g1;
    g1.vendor = GpuVendor::Amd;
    g1.name = "Radeon PRO W7900";
    g1.util = 0.0;
    g1.mem_total_bytes = 48ull << 30;
    g1.mem_used_bytes = 0;
    s.gpus.push_back(g1);
    return s;
}

Bytes device_info_frame(uint8_t board) {
    dgxi_device_info_t di;
    std::memset(&di, 0, sizeof di);
    di.proto_version = DGXI_PROTO_VERSION;
    di.board_type = board;
    di.hw_revision = 1;
    di.width = board == DGXI_BOARD_MATRIX_80X8 ? 80 : 25;
    di.height = board == DGXI_BOARD_MATRIX_80X8 ? 8 : 1;
    di.fw_version = 0x000100;
    di.caps = DGXI_DEVCAP_BRIGHTNESS | DGXI_DEVCAP_ROTATE | (board == DGXI_BOARD_MATRIX_80X8 ? DGXI_DEVCAP_TEXT : 0u);
    di.max_payload = DGXI_MAX_PAYLOAD;
    std::memcpy(di.serial, "E6614103E7452D2F", 16);  // exactly 16 chars, no NUL
    const char* nm = board == DGXI_BOARD_MATRIX_80X8 ? "DGXI Matrix 80x8" : "DGXI Lite 25";
    std::memcpy(di.name, nm, std::strlen(nm));  // "DGXI Matrix 80x8" fills all 16 bytes
    const auto* p = reinterpret_cast<const uint8_t*>(&di);
    return encode_frame(DGXI_MSG_DEVICE_INFO, 0, Bytes(p, p + sizeof di));
}

std::string hex(const Bytes& b) {
    std::ostringstream o;
    for (size_t i = 0; i < b.size(); ++i) {
        char x[4];
        std::snprintf(x, sizeof x, "%02x", b[i]);
        o << x << ((i % 16 == 15 || i + 1 == b.size()) ? "\n" : " ");
    }
    return o.str();
}

void check_vector(const std::string& name, const Bytes& bytes) {
    const std::string path = std::string(DGXI_VECTORS_DIR) + "/" + name;
    const char* regen = std::getenv("DGXI_REGEN_VECTORS");
    if (regen && *regen == '1') {
        std::ofstream(path + ".bin", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),
                                                             static_cast<std::streamsize>(bytes.size()));
        std::ofstream(path + ".hex") << hex(bytes);
        std::printf("  wrote %s.bin (%zu bytes)\n", path.c_str(), bytes.size());
        return;
    }
    std::ifstream f(path + ".bin", std::ios::binary);
    CHECK(f.good());
    Bytes golden((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (golden != bytes) {
        std::fprintf(stderr, "  vector %s differs from the encoder output (protocol change?)\n", name.c_str());
        ++t::g_failures;
    }
}

}  // namespace

TEST(golden_vectors) {
    check_vector("host_hello", encode_frame(DGXI_MSG_HELLO, 0, encode_hello(500, 0x000100, "spark-a1b2")));
    check_vector("host_metrics_spark", encode_frame(DGXI_MSG_METRICS, 1, encode_metrics(spark_snapshot(), 500)));
    check_vector("host_metrics_workstation",
                 encode_frame(DGXI_MSG_METRICS, 2, encode_metrics(workstation_snapshot(), 250)));
    dgxi_config_t c{};
    c.brightness = 128;
    c.display_mode = DGXI_MODE_AUTO;
    c.rotation = 1;
    c.host_timeout_ms = 0;
    check_vector("host_set_config", encode_frame(DGXI_MSG_SET_CONFIG, 3, encode_config(c)));
    check_vector("host_goodbye", encode_frame(DGXI_MSG_GOODBYE, 4, {}));
    check_vector("dev_device_info_lite", device_info_frame(DGXI_BOARD_LITE_25));
    check_vector("dev_device_info_matrix", device_info_frame(DGXI_BOARD_MATRIX_80X8));
    const uint8_t ack[4] = {3, 0, DGXI_MSG_SET_CONFIG, DGXI_ACK_OK};
    check_vector("dev_ack", encode_frame(DGXI_MSG_ACK, 1, Bytes(ack, ack + 4)));
    const char* text = "boot ok";
    Bytes log = {1};
    log.insert(log.end(), text, text + std::strlen(text));
    check_vector("dev_log", encode_frame(DGXI_MSG_LOG, 2, log));
}

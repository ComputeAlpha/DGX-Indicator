// Fake DGX-Indicator device on a pseudo-terminal. Used by dgxi-sim (manual
// testing without hardware) and by the end-to-end test.
//
// decode_metrics() is written the way the firmware should do it: plain C
// codec + packed protocol structs + dgxi_section_copy() for the append-only
// compatibility rule. Treat it as the reference for the firmware parser.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

extern "C" {
#include "dgxi_codec.h"
}

namespace dgxi {

struct DecodedMetrics {
    dgxi_metrics_hdr_t hdr{};
    bool has_cpu = false, has_mem = false;
    dgxi_cpu_t cpu{};
    std::vector<uint8_t> cores;
    dgxi_memory_t mem{};
    std::vector<dgxi_disk_t> disks;  // indexed by section index
    std::vector<dgxi_gpu_t> gpus;
    unsigned unknown_sections = 0;
};

// Returns false if the payload is malformed.
bool decode_metrics(const uint8_t* payload, size_t len, DecodedMetrics& out);

class FakeDevice {
public:
    FakeDevice(uint8_t board_type, bool answer_hello = true);
    ~FakeDevice();

    // Creates the pty; slave_path is what the daemon should open.
    bool open(std::string& slave_path);
    int fd() const { return master_; }

    // Reads whatever is available (waits up to timeout_ms) and handles it.
    // Returns false if the pty failed.
    bool pump(int timeout_ms);

    // Statistics / last state
    unsigned hellos = 0, metrics = 0, configs = 0, goodbyes = 0, bad_frames = 0, unknown = 0;
    dgxi_hello_t last_hello{};
    dgxi_config_t last_config{};
    DecodedMetrics last_metrics;
    bool metrics_updated = false;  // set on each METRICS, caller may clear

private:
    void handle(const dgxi_frame_t& f);
    void reply(uint8_t type, const void* payload, uint16_t len);

    uint8_t board_;
    bool answer_hello_;
    int master_ = -1, slave_keepalive_ = -1;
    uint16_t seq_ = 0;
    dgxi_decoder_t dec_;
};

}  // namespace dgxi

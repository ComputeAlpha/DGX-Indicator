#include "fake_device.h"

#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace dgxi {

bool decode_metrics(const uint8_t* payload, size_t len, DecodedMetrics& out) {
    out = DecodedMetrics{};
    dgxi_section_iter_t it;
    if (!dgxi_metrics_begin(payload, len, &out.hdr, &it)) return false;
    dgxi_section_t s;
    int r;
    while ((r = dgxi_metrics_next(&it, &s)) == 1) {
        switch (s.id) {
            case DGXI_SEC_CPU:
                dgxi_section_copy(&s, &out.cpu, sizeof out.cpu);
                out.has_cpu = true;
                break;
            case DGXI_SEC_CPU_CORES:
                out.cores.assign(s.body, s.body + s.len);
                break;
            case DGXI_SEC_MEMORY:
                dgxi_section_copy(&s, &out.mem, sizeof out.mem);
                out.has_mem = true;
                break;
            case DGXI_SEC_DISK:
                if (s.index < DGXI_MAX_DISKS) {
                    if (out.disks.size() <= s.index) out.disks.resize(s.index + 1u);
                    dgxi_section_copy(&s, &out.disks[s.index], sizeof(dgxi_disk_t));
                }
                break;
            case DGXI_SEC_GPU:
                if (s.index < DGXI_MAX_GPUS) {
                    if (out.gpus.size() <= s.index) out.gpus.resize(s.index + 1u);
                    dgxi_section_copy(&s, &out.gpus[s.index], sizeof(dgxi_gpu_t));
                }
                break;
            default:
                out.unknown_sections++;  // forward compatibility: skip
        }
    }
    return r == 0;
}

FakeDevice::FakeDevice(uint8_t board_type, bool answer_hello) : board_(board_type), answer_hello_(answer_hello) {
    dgxi_decoder_init(&dec_);
}

FakeDevice::~FakeDevice() {
    if (master_ >= 0) ::close(master_);
    if (slave_keepalive_ >= 0) ::close(slave_keepalive_);
}

bool FakeDevice::open(std::string& slave_path) {
    master_ = ::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (master_ < 0 || ::grantpt(master_) != 0 || ::unlockpt(master_) != 0) return false;
    const char* name = ::ptsname(master_);
    if (!name) return false;
    slave_path = name;
    // Keep a slave fd open (in raw mode) so the master never sees EIO while
    // the daemon is not connected, and so nothing is echoed back.
    slave_keepalive_ = ::open(name, O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (slave_keepalive_ < 0) return false;
    termios t{};
    ::tcgetattr(slave_keepalive_, &t);
    ::cfmakeraw(&t);
    ::tcsetattr(slave_keepalive_, TCSANOW, &t);
    ::fcntl(master_, F_SETFL, ::fcntl(master_, F_GETFL) | O_NONBLOCK);
    return true;
}

bool FakeDevice::pump(int timeout_ms) {
    pollfd p{master_, POLLIN, 0};
    int r = ::poll(&p, 1, timeout_ms);
    if (r < 0) return errno == EINTR;
    if (r == 0) return true;
    uint8_t buf[1024];
    for (;;) {
        ssize_t n = ::read(master_, buf, sizeof buf);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) return true;
            return false;
        }
        if (n == 0) return true;
        for (ssize_t i = 0; i < n; ++i) {
            dgxi_frame_t f;
            dgxi_dec_result_t d = dgxi_decoder_push(&dec_, buf[i], &f);
            if (d == DGXI_DEC_FRAME) handle(f);
            else if (d < 0) ++bad_frames;
        }
    }
}

void FakeDevice::reply(uint8_t type, const void* payload, uint16_t len) {
    uint8_t out[DGXI_MAX_WIRE_FRAME];
    size_t n = dgxi_frame_encode(type, seq_++, static_cast<const uint8_t*>(payload), len, out, sizeof out);
    size_t off = 0;
    while (off < n) {
        ssize_t w = ::write(master_, out + off, n - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN) {
                pollfd p{master_, POLLOUT, 0};
                ::poll(&p, 1, 100);
                continue;
            }
            return;
        }
        off += static_cast<size_t>(w);
    }
}

void FakeDevice::handle(const dgxi_frame_t& f) {
    switch (f.type) {
        case DGXI_MSG_HELLO: {
            ++hellos;
            dgxi_section_t s{0, 0, f.len, f.payload};
            dgxi_section_copy(&s, &last_hello, sizeof last_hello);
            if (!answer_hello_) break;
            dgxi_device_info_t di;
            std::memset(&di, 0, sizeof di);
            di.proto_version = DGXI_PROTO_VERSION;
            di.board_type = board_;
            di.hw_revision = 1;
            di.width = board_ == DGXI_BOARD_MATRIX_80X8 ? 80 : 25;
            di.height = board_ == DGXI_BOARD_MATRIX_80X8 ? 8 : 1;
            di.fw_version = 0x000100;  // 0.1.0
            di.caps = DGXI_DEVCAP_BRIGHTNESS | DGXI_DEVCAP_ROTATE |
                      (board_ == DGXI_BOARD_MATRIX_80X8 ? DGXI_DEVCAP_TEXT : 0u);
            di.max_payload = DGXI_MAX_PAYLOAD;
            std::memcpy(di.serial, "SIM0000000000001", sizeof di.serial);  // full width, no NUL
            const char* nm = board_ == DGXI_BOARD_MATRIX_80X8 ? "Sim Matrix 80x8" : "Sim Lite 25";
            std::memcpy(di.name, nm, std::strlen(nm));
            reply(DGXI_MSG_DEVICE_INFO, &di, sizeof di);
            break;
        }
        case DGXI_MSG_SET_CONFIG: {
            ++configs;
            dgxi_section_t s{0, 0, f.len, f.payload};
            dgxi_section_copy(&s, &last_config, sizeof last_config);
            dgxi_ack_t ack{f.seq, f.type, DGXI_ACK_OK};
            reply(DGXI_MSG_ACK, &ack, sizeof ack);
            break;
        }
        case DGXI_MSG_METRICS:
            ++metrics;
            if (decode_metrics(f.payload, f.len, last_metrics)) metrics_updated = true;
            else ++bad_frames;
            break;
        case DGXI_MSG_GOODBYE:
            ++goodbyes;
            break;
        default:
            ++unknown;
    }
}

}  // namespace dgxi

#include "device_link.h"

#include "log.h"

namespace dgxi {

namespace {
constexpr size_t kMaxPending = 4 * DGXI_MAX_WIRE_FRAME;
}

DeviceLink::DeviceLink(std::string path, std::string label) : path_(std::move(path)), label_(std::move(label)) {
    dgxi_decoder_init(&dec_);
}

bool DeviceLink::open() {
    std::string err;
    if (!port_.open(path_, err)) {
        LOGD("%s: open failed: %s", path_.c_str(), err.c_str());
        return false;
    }
    pending_.clear();
    pending_off_ = 0;
    dgxi_decoder_init(&dec_);
    info_.reset();
    last_hello_ms = 0;
    config_sent = false;
    // A lone delimiter terminates any half-received frame in the device decoder.
    pending_.push_back(0x00);
    LOGI("%s: opened (%s)", path_.c_str(), label_.c_str());
    return true;
}

void DeviceLink::close() {
    if (port_.is_open()) {
        LOGI("%s: closed (sent %u, dropped %u)", path_.c_str(), frames_sent_, frames_dropped_);
    }
    port_.close();
    info_.reset();
}

void DeviceLink::send(uint8_t type, const Bytes& payload, bool droppable) {
    if (!port_.is_open()) return;
    // Only drop when the device really is not draining: frames queued in this
    // same tick (HELLO, SET_CONFIG) are flushed first.
    if (droppable && has_pending() && (!flush() || has_pending())) {
        ++frames_dropped_;
        return;
    }
    Bytes frame = encode_frame(type, seq_++, payload);
    if (frame.empty()) {
        LOGE("%s: payload too large (%zu bytes), frame not sent", path_.c_str(), payload.size());
        return;
    }
    if (pending_.size() - pending_off_ + frame.size() > kMaxPending) {
        ++frames_dropped_;
        return;
    }
    if (pending_off_ == pending_.size()) {
        pending_.clear();
        pending_off_ = 0;
    }
    pending_.insert(pending_.end(), frame.begin(), frame.end());
    ++frames_sent_;
}

bool DeviceLink::flush() {
    while (has_pending()) {
        long n = port_.write_some(pending_.data() + pending_off_, pending_.size() - pending_off_);
        if (n < 0) return false;
        if (n == 0) break;  // would block; poll for POLLOUT
        pending_off_ += static_cast<size_t>(n);
    }
    if (!has_pending()) {
        pending_.clear();
        pending_off_ = 0;
    }
    return true;
}

bool DeviceLink::on_readable(uint64_t /*now_ms*/) {
    uint8_t buf[512];
    for (;;) {
        long n = port_.read_some(buf, sizeof buf);
        if (n < 0) return false;
        if (n == 0) return true;
        for (long i = 0; i < n; ++i) {
            dgxi_frame_t f;
            dgxi_dec_result_t r = dgxi_decoder_push(&dec_, buf[i], &f);
            if (r == DGXI_DEC_FRAME) {
                handle_frame(f);
            } else if (r < 0) {
                LOGD("%s: dropped bad frame from device (%d)", path_.c_str(), static_cast<int>(r));
            }
        }
    }
}

void DeviceLink::handle_frame(const dgxi_frame_t& f) {
    switch (f.type) {
        case DGXI_MSG_DEVICE_INFO: {
            DeviceInfo di;
            if (!decode_device_info(f.payload, f.len, di)) {
                LOGW("%s: malformed DEVICE_INFO (%u bytes)", path_.c_str(), f.len);
                return;
            }
            const bool first = !info_;
            info_ = di;
            if (first) {
                LOGI("%s: device '%s' board=%s %ux%u fw=%s proto=%u serial=%s", path_.c_str(), di.name.c_str(),
                     board_type_name(di.board_type).c_str(), di.width, di.height,
                     version_string(di.fw_version).c_str(), di.proto_version, di.serial.c_str());
            }
            break;
        }
        case DGXI_MSG_ACK: {
            if (f.len >= sizeof(dgxi_ack_t)) {
                uint16_t seq = dgxi_rd_u16(f.payload);
                uint8_t type = f.payload[2], status = f.payload[3];
                if (status != DGXI_ACK_OK)
                    LOGW("%s: device rejected msg 0x%02x seq %u (status %u)", path_.c_str(), type, seq, status);
                else
                    LOGD("%s: ack msg 0x%02x seq %u", path_.c_str(), type, seq);
            }
            break;
        }
        case DGXI_MSG_LOG: {
            if (f.len >= 1) {
                std::string text(reinterpret_cast<const char*>(f.payload + 1), f.len - 1u);
                static const LogLevel lv[] = {LogLevel::Debug, LogLevel::Info, LogLevel::Warn, LogLevel::Error};
                logf(lv[f.payload[0] & 3], "%s: [fw] %s", path_.c_str(), text.c_str());
            }
            break;
        }
        default:
            LOGD("%s: ignoring device msg 0x%02x", path_.c_str(), f.type);
    }
}

}  // namespace dgxi

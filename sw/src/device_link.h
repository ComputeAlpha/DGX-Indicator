#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "dgxi_codec.h"
#include "serial.h"
#include "serializer.h"

namespace dgxi {

// One connected display. Owns the port, a bounded TX queue and the RX decoder.
class DeviceLink {
public:
    DeviceLink(std::string path, std::string label);

    bool open();
    void close();
    bool is_open() const { return port_.is_open(); }
    int fd() const { return port_.fd(); }
    const std::string& path() const { return path_; }
    const std::string& label() const { return label_; }

    // Queues a frame. Droppable frames (METRICS) are skipped when the device
    // is not draining its input, so stale data never piles up.
    void send(uint8_t type, const Bytes& payload, bool droppable);
    bool has_pending() const { return pending_off_ < pending_.size(); }

    // I/O; return false on a fatal error (device gone), caller closes the link.
    bool flush();
    bool on_readable(uint64_t now_ms);

    // Handshake state
    const std::optional<DeviceInfo>& info() const { return info_; }
    uint64_t last_hello_ms = 0;
    bool config_sent = false;

    uint32_t frames_sent() const { return frames_sent_; }
    uint32_t frames_dropped() const { return frames_dropped_; }

private:
    void handle_frame(const dgxi_frame_t& f);

    std::string path_, label_;
    SerialPort port_;
    Bytes pending_;
    size_t pending_off_ = 0;
    uint16_t seq_ = 0;
    dgxi_decoder_t dec_;
    std::optional<DeviceInfo> info_;
    uint32_t frames_sent_ = 0, frames_dropped_ = 0;
};

}  // namespace dgxi

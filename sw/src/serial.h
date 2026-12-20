#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dgxi {

// USB-serial port as seen in sysfs.
struct PortInfo {
    std::string dev_path;  // /dev/ttyACM0
    std::string vid, pid;  // lower-case hex, "" if not USB
    std::string manufacturer, product, serial;
};

struct MatchRule {
    std::string product_substr;        // matched against iProduct, "" = disabled
    std::vector<std::string> usb_ids;  // "vvvv:pppp", lower-case hex
};

// Enumerates ttyACM* / ttyUSB* ports. root is a sysfs prefix for tests.
std::vector<PortInfo> list_serial_ports(const std::string& root = "");
bool port_matches(const PortInfo& p, const MatchRule& rule);

// Raw, non-blocking serial port. Takes an exclusive flock so two daemons
// cannot fight over one display.
class SerialPort {
public:
    SerialPort() = default;
    ~SerialPort();
    SerialPort(const SerialPort&) = delete;
    SerialPort& operator=(const SerialPort&) = delete;

    bool open(const std::string& path, std::string& err);
    void close();
    int fd() const { return fd_; }
    bool is_open() const { return fd_ >= 0; }

    // Returns bytes written (may be partial), 0 if it would block, -1 on error.
    long write_some(const uint8_t* data, size_t len);
    // Returns bytes read, 0 if nothing available, -1 on error / hang-up.
    long read_some(uint8_t* data, size_t cap);

private:
    int fd_ = -1;
};

}  // namespace dgxi

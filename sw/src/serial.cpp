#include "serial.h"

#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "util.h"

namespace dgxi {

std::vector<PortInfo> list_serial_ports(const std::string& root) {
    std::vector<PortInfo> out;
    const std::string cls = root + "/sys/class/tty";
    for (const auto& name : list_dir(cls)) {
        if (!starts_with(name, "ttyACM") && !starts_with(name, "ttyUSB")) continue;
        PortInfo p;
        p.dev_path = "/dev/" + name;
        char real[PATH_MAX];
        std::string dev = cls + "/" + name + "/device";
        if (::realpath(dev.c_str(), real)) {
            // Walk up from the interface to the USB device (has idVendor).
            std::string dir = real;
            for (int i = 0; i < 4 && !dir.empty(); ++i) {
                if (path_exists(dir + "/idVendor")) {
                    p.vid = to_lower(read_line(dir + "/idVendor").value_or(""));
                    p.pid = to_lower(read_line(dir + "/idProduct").value_or(""));
                    p.manufacturer = read_line(dir + "/manufacturer").value_or("");
                    p.product = read_line(dir + "/product").value_or("");
                    p.serial = read_line(dir + "/serial").value_or("");
                    break;
                }
                auto slash = dir.rfind('/');
                if (slash == std::string::npos || slash == 0) break;
                dir.resize(slash);
            }
        }
        out.push_back(std::move(p));
    }
    return out;
}

bool port_matches(const PortInfo& p, const MatchRule& rule) {
    if (!rule.product_substr.empty() && p.product.find(rule.product_substr) != std::string::npos) return true;
    if (!p.vid.empty()) {
        const std::string id = p.vid + ":" + p.pid;
        for (const auto& u : rule.usb_ids)
            if (to_lower(u) == id) return true;
    }
    return false;
}

SerialPort::~SerialPort() { close(); }

bool SerialPort::open(const std::string& path, std::string& err) {
    close();
    int fd = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        err = std::strerror(errno);
        return false;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        err = "port is in use (locked by another process)";
        ::close(fd);
        return false;
    }
    termios tio{};
    if (::tcgetattr(fd, &tio) == 0) {
        ::cfmakeraw(&tio);
        tio.c_cflag |= CLOCAL | CREAD;
        tio.c_cflag &= ~static_cast<tcflag_t>(CRTSCTS);
        // VMIN=1 + O_NONBLOCK: "no data" is EAGAIN, so read()==0 means hang-up.
        tio.c_cc[VMIN] = 1;
        tio.c_cc[VTIME] = 0;
        ::cfsetispeed(&tio, B115200);  // ignored by USB CDC, set for USB-UART bridges
        ::cfsetospeed(&tio, B115200);
        ::tcsetattr(fd, TCSANOW, &tio);
    }
    // Assert DTR/RTS: TinyUSB's tud_cdc_connected() requires DTR. Fails
    // harmlessly on ptys.
    int bits = TIOCM_DTR | TIOCM_RTS;
    ::ioctl(fd, TIOCMBIS, &bits);
    ::tcflush(fd, TCIOFLUSH);
    fd_ = fd;
    return true;
}

void SerialPort::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

long SerialPort::write_some(const uint8_t* data, size_t len) {
    for (;;) {
        ssize_t n = ::write(fd_, data, len);
        if (n >= 0) return static_cast<long>(n);
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        return -1;
    }
}

long SerialPort::read_some(uint8_t* data, size_t cap) {
    for (;;) {
        ssize_t n = ::read(fd_, data, cap);
        if (n > 0) return static_cast<long>(n);
        if (n == 0) return -1;  // hang-up / EOF
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        return -1;
    }
}

}  // namespace dgxi

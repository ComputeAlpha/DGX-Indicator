// dgxi-sim: a fake DGX-Indicator on a pseudo-terminal, for developing and
// testing the host daemon without hardware. Renders a reference picture of
// what the lite (25-LED) firmware could show, or a text summary for the
// 80x8 matrix.
//
//   ./dgxi-sim --board lite            # prints the pty path
//   ./dgx-indicatord -d /dev/pts/N --config /dev/null
#include <unistd.h>

#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <string>

#include "fake_device.h"

using namespace dgxi;

namespace {

volatile std::sig_atomic_t g_stop = 0;

struct Rgb {
    int r, g, b;
};

double util_frac(uint16_t u) { return u == DGXI_NA_U16 ? 0.0 : std::min(1.0, u / 10000.0); }

// Reference layout for the 25-LED bar (see PROTOCOL.md "Presentation"):
// one segment per {CPU+RAM, GPU0+VRAM0, GPU1+VRAM1}, separated by one dark
// LED; utilisation = fill, memory = single contrasting dot.
void render_lite(const DecodedMetrics& m, std::string& line) {
    constexpr int N = 25;
    Rgb px[N];
    for (auto& p : px) p = {0, 0, 0};
    struct Seg {
        double fill, dot;
        Rgb color;
    } seg[3];
    int n = 0;
    seg[n++] = {util_frac(m.cpu.util), util_frac(m.mem.util), {0, 160, 255}};
    static const Rgb gpu_colors[2] = {{118, 185, 0}, {200, 0, 255}};
    for (size_t i = 0; i < m.gpus.size() && n < 3; ++i) {
        const auto& g = m.gpus[i];
        double dot = (g.flags & DGXI_GPUF_MEM_VALID) ? util_frac(g.mem_util) : -1.0;
        seg[n] = {util_frac(g.util), dot, gpu_colors[i]};
        ++n;
    }
    const int usable = N - (n - 1);
    int start = 0;
    for (int s = 0; s < n; ++s) {
        int w = usable / n + (s < usable % n ? 1 : 0);
        int lit = static_cast<int>(std::lround(seg[s].fill * w));
        for (int k = 0; k < w; ++k) {
            Rgb c = seg[s].color;
            if (k >= lit) c = {c.r / 10, c.g / 10, c.b / 10};  // dim background
            px[start + k] = c;
        }
        if (seg[s].dot >= 0.0) {
            int d = static_cast<int>(std::lround(seg[s].dot * (w - 1)));
            px[start + d] = {255, 255, 255};
        }
        start += w + 1;
    }
    char buf[64];
    line.clear();
    for (const auto& p : px) {
        std::snprintf(buf, sizeof buf, "\x1b[38;2;%d;%d;%dm\u25CF", p.r, p.g, p.b);
        line += buf;
    }
    line += "\x1b[0m";
}

std::string pct(uint16_t u) {
    if (u == DGXI_NA_U16) return "  n/a";
    char b[16];
    std::snprintf(b, sizeof b, "%4.1f%%", u / 100.0);
    return b;
}

std::string summary(const DecodedMetrics& m) {
    char b[256];
    std::string s;
    std::snprintf(b, sizeof b, "CPU %s", pct(m.cpu.util).c_str());
    s += b;
    if (m.cpu.temp_dc != DGXI_NA_I16) {
        std::snprintf(b, sizeof b, " %.0fC", m.cpu.temp_dc / 10.0);
        s += b;
    }
    std::snprintf(b, sizeof b, " | RAM %s %.1f/%.1fG", pct(m.mem.util).c_str(), m.mem.used_mib / 1024.0,
                  m.mem.total_mib / 1024.0);
    s += b;
    for (size_t i = 0; i < m.gpus.size(); ++i) {
        const auto& g = m.gpus[i];
        std::string name(g.name, strnlen(g.name, sizeof g.name));
        std::snprintf(b, sizeof b, " | GPU%zu %s %s mem %s%s", i, name.c_str(), pct(g.util).c_str(),
                      pct(g.mem_util).c_str(), (g.flags & DGXI_GPUF_MEM_UNIFIED) ? "(uni)" : "");
        s += b;
    }
    for (size_t i = 0; i < m.disks.size(); ++i) {
        const auto& d = m.disks[i];
        std::string name(d.name, strnlen(d.name, sizeof d.name));
        std::snprintf(b, sizeof b, " | %s %s r%uK w%uK", name.c_str(), pct(d.busy).c_str(), d.read_kibps,
                      d.write_kibps);
        s += b;
    }
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    uint8_t board = DGXI_BOARD_LITE_25;
    bool answer = true, scroll = false;
    long frames = -1;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--board" && i + 1 < argc) {
            std::string b = argv[++i];
            board = b == "matrix" ? DGXI_BOARD_MATRIX_80X8 : DGXI_BOARD_LITE_25;
        } else if (a == "--no-hello") {
            answer = false;
        } else if (a == "--frames" && i + 1 < argc) {
            frames = std::strtol(argv[++i], nullptr, 10);
        } else if (a == "--scroll") {
            scroll = true;
        } else {
            std::printf("usage: dgxi-sim [--board lite|matrix] [--no-hello] [--frames N] [--scroll]\n");
            return a == "-h" || a == "--help" ? 0 : 2;
        }
    }
    std::signal(SIGINT, [](int) { g_stop = 1; });
    std::signal(SIGTERM, [](int) { g_stop = 1; });

    FakeDevice dev(board, answer);
    std::string path;
    if (!dev.open(path)) {
        std::perror("pty");
        return 1;
    }
    std::printf("dgxi-sim: %s board on %s\n  run: dgx-indicatord --config /dev/null -d %s\n",
                board == DGXI_BOARD_MATRIX_80X8 ? "matrix-80x8" : "lite-25", path.c_str(), path.c_str());
    std::fflush(stdout);

    unsigned hellos = 0, configs = 0, goodbyes = 0;
    while (!g_stop && dev.pump(200)) {
        if (dev.hellos != hellos) {
            hellos = dev.hellos;
            std::string hn(dev.last_hello.hostname, strnlen(dev.last_hello.hostname, sizeof dev.last_hello.hostname));
            std::printf("\nHELLO proto=%u interval=%ums host=%s\n", dev.last_hello.proto_version,
                        dev.last_hello.interval_ms, hn.c_str());
        }
        if (dev.configs != configs) {
            configs = dev.configs;
            std::printf("\nSET_CONFIG brightness=%u mode=%u rotation=%u timeout=%u\n", dev.last_config.brightness,
                        dev.last_config.display_mode, dev.last_config.rotation, dev.last_config.host_timeout_ms);
        }
        if (dev.goodbyes != goodbyes) {
            goodbyes = dev.goodbyes;
            std::printf("\nGOODBYE (host stopped)\n");
        }
        if (dev.metrics_updated) {
            dev.metrics_updated = false;
            std::string bar;
            if (board == DGXI_BOARD_LITE_25) render_lite(dev.last_metrics, bar);
            std::printf("%s%s %s\x1b[K%s", scroll ? "" : "\r", bar.c_str(), summary(dev.last_metrics).c_str(),
                        scroll ? "\n" : "");
            std::fflush(stdout);
            if (frames > 0 && static_cast<long>(dev.metrics) >= frames) break;
        }
    }
    std::printf("\nmetrics=%u bad_frames=%u\n", dev.metrics, dev.bad_frames);
    return 0;
}

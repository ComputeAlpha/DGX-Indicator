// dgx-indicatord: streams CPU / RAM / disk / GPU utilisation to DGX-Indicator
// USB displays (lite 25-LED bar and 80x8 matrix) using the protocol in
// protocol/dgxi_protocol.h.
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "collector.h"
#include "config.h"
#include "daemon.h"
#include "log.h"
#include "serial.h"
#include "util.h"
#include "version.h"

using namespace dgxi;

namespace {

void usage() {
    std::printf(
        "Usage: dgx-indicatord [options]\n"
        "\n"
        "Streams CPU/RAM/disk/GPU utilisation to DGX-Indicator USB displays.\n"
        "\n"
        "Options:\n"
        "  -c, --config PATH     config file (default %s)\n"
        "  -d, --device PATH     use this serial device (repeatable; disables auto-discovery)\n"
        "  -i, --interval-ms N   update period in ms (50..10000)\n"
        "  -l, --log-level LVL   debug|info|warn|error\n"
        "  -s, --set KEY=VALUE   override any config key (repeatable)\n"
        "      --list            list serial ports and whether they match\n"
        "      --dump            print one metrics sample as JSON and exit\n"
        "      --max-ticks N     exit after N updates (testing)\n"
        "      --root PATH       read /proc and /sys below PATH (testing)\n"
        "  -V, --version         print version\n"
        "  -h, --help            this help\n",
        DGXI_DEFAULT_CONFIG_PATH);
}

std::string json_str(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (static_cast<unsigned char>(c) < 0x20) continue;
        o += c;
    }
    return o + "\"";
}

template <typename T>
std::string opt_num(const std::optional<T>& v, int prec = 1) {
    if (!v) return "null";
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", prec, static_cast<double>(*v));
    return b;
}

std::string num(double v, int prec = 1) {
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", prec, v);
    return b;
}

int cmd_dump(const Config& cfg, const std::string& root) {
    CollectorOptions o;
    o.root = root;
    o.cpu_temp_path = cfg.cpu_temp_path;
    o.disks = cfg.disks;
    o.nvml = cfg.gpu_nvml;
    o.amdgpu = cfg.gpu_amdgpu;
    Collector col(o);
    col.sample(monotonic_ms());
    ::usleep(static_cast<useconds_t>(cfg.interval_ms) * 1000u);
    Snapshot s = col.sample(monotonic_ms());

    const double MiB = 1024.0 * 1024.0, GiB = MiB * 1024.0;
    std::printf("{\n  \"cpu\": {\"util_pct\": %s, \"iowait_pct\": %s, \"temp_c\": %s, \"freq_mhz\": %s, \"load1\": %s,\n",
                num(s.cpu.util * 100).c_str(), num(s.cpu.iowait * 100).c_str(), opt_num(s.cpu.temp_c).c_str(),
                opt_num(s.cpu.freq_mhz, 0).c_str(), num(s.cpu.load1, 2).c_str());
    std::printf("          \"cores_pct\": [");
    for (size_t i = 0; i < s.cpu.cores.size(); ++i) {
        const auto& c = s.cpu.cores[i];
        std::printf("%s%s", i ? ", " : "", c ? num(*c * 100, 0).c_str() : "null");
    }
    std::printf("]},\n");
    std::printf("  \"memory\": {\"total_mib\": %s, \"used_mib\": %s, \"swap_total_mib\": %s, \"swap_used_mib\": %s},\n",
                num(s.mem.total_bytes / MiB, 0).c_str(), num(s.mem.used_bytes / MiB, 0).c_str(),
                num(s.mem.swap_total_bytes / MiB, 0).c_str(), num(s.mem.swap_used_bytes / MiB, 0).c_str());
    std::printf("  \"disks\": [");
    for (size_t i = 0; i < s.disks.size(); ++i) {
        const auto& d = s.disks[i];
        std::printf("%s\n    {\"name\": %s, \"busy_pct\": %s, \"read_kibps\": %s, \"write_kibps\": %s, "
                    "\"space_used_gib\": %s, \"space_total_gib\": %s}",
                    i ? "," : "", json_str(d.name).c_str(), num(d.busy * 100).c_str(), num(d.read_bps / 1024, 0).c_str(),
                    num(d.write_bps / 1024, 0).c_str(),
                    d.space_used_bytes ? num(*d.space_used_bytes / GiB).c_str() : "null",
                    d.space_total_bytes ? num(*d.space_total_bytes / GiB).c_str() : "null");
    }
    std::printf("%s],\n  \"gpus\": [", s.disks.empty() ? "" : "\n  ");
    for (size_t i = 0; i < s.gpus.size(); ++i) {
        const auto& g = s.gpus[i];
        std::printf("%s\n    {\"name\": %s, \"vendor\": %d, \"util_pct\": %s, \"mem_unified\": %s, "
                    "\"mem_used_mib\": %s, \"mem_total_mib\": %s, \"temp_c\": %s, \"power_w\": %s, "
                    "\"power_limit_w\": %s}",
                    i ? "," : "", json_str(g.name).c_str(), static_cast<int>(g.vendor), num(g.util * 100).c_str(),
                    g.mem_unified ? "true" : "false",
                    g.mem_used_bytes ? num(*g.mem_used_bytes / MiB, 0).c_str() : "null",
                    g.mem_total_bytes ? num(*g.mem_total_bytes / MiB, 0).c_str() : "null",
                    opt_num(g.temp_c).c_str(), opt_num(g.power_w).c_str(), opt_num(g.power_limit_w).c_str());
    }
    std::printf("%s]\n}\n", s.gpus.empty() ? "" : "\n  ");
    return 0;
}

int cmd_list(const Config& cfg) {
    MatchRule rule{cfg.match_product, cfg.match_usb_ids};
    auto ports = list_serial_ports();
    if (ports.empty()) std::printf("no ttyACM*/ttyUSB* ports found\n");
    for (const auto& p : ports) {
        std::printf("%-14s %s  %s:%s  %-20s %-28s serial=%s\n", p.dev_path.c_str(),
                    port_matches(p, rule) ? "MATCH" : "     ", p.vid.empty() ? "----" : p.vid.c_str(),
                    p.pid.empty() ? "----" : p.pid.c_str(), p.manufacturer.c_str(), p.product.c_str(),
                    p.serial.c_str());
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string config_path;
    bool config_explicit = false;
    std::vector<std::string> devices;
    std::vector<std::pair<std::string, std::string>> overrides;
    std::string root;
    long max_ticks = -1;
    bool do_list = false, do_dump = false;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto need = [&](const char* what) -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "missing value for %s\n", what);
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "-c" || a == "--config") {
            config_path = need("--config");
            config_explicit = true;
        } else if (a == "-d" || a == "--device") {
            devices.push_back(need("--device"));
        } else if (a == "-i" || a == "--interval-ms") {
            overrides.emplace_back("interval_ms", need("--interval-ms"));
        } else if (a == "-l" || a == "--log-level") {
            overrides.emplace_back("log_level", need("--log-level"));
        } else if (a == "-s" || a == "--set") {
            std::string kv = need("--set");
            auto eq = kv.find('=');
            if (eq == std::string::npos) {
                std::fprintf(stderr, "--set expects KEY=VALUE\n");
                return 2;
            }
            overrides.emplace_back(trim(kv.substr(0, eq)), kv.substr(eq + 1));
        } else if (a == "--list") {
            do_list = true;
        } else if (a == "--dump") {
            do_dump = true;
        } else if (a == "--max-ticks") {
            max_ticks = std::strtol(need("--max-ticks").c_str(), nullptr, 10);
        } else if (a == "--root") {
            root = need("--root");
        } else if (a == "-V" || a == "--version") {
            std::printf("dgx-indicatord %s (protocol v%u)\n", DGXI_HOST_VERSION_STR, DGXI_PROTO_VERSION);
            return 0;
        } else if (a == "-h" || a == "--help") {
            usage();
            return 0;
        } else {
            std::fprintf(stderr, "unknown option '%s' (see --help)\n", a.c_str());
            return 2;
        }
    }

    Config cfg;
    if (!config_explicit) config_path = DGXI_DEFAULT_CONFIG_PATH;
    if (!config_path.empty()) {
        std::vector<std::string> errors;
        if (!load_config_file(config_path, cfg, errors)) {
            if (config_explicit) {
                std::fprintf(stderr, "cannot read config file %s\n", config_path.c_str());
                return 1;
            }
            config_path.clear();  // default file absent: built-in defaults
        }
        for (const auto& e : errors) std::fprintf(stderr, "config: %s\n", e.c_str());
    }
    for (const auto& [k, v] : overrides) {
        std::string err;
        if (!apply_config_kv(cfg, k, v, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 2;
        }
    }
    if (!devices.empty()) cfg.devices = devices;

    LogLevel lvl;
    if (log_parse_level(cfg.log_level, lvl)) log_set_level(lvl);

    if (do_list) return cmd_list(cfg);
    if (do_dump) return cmd_dump(cfg, root);

    DaemonOptions opt;
    opt.config_path = config_path;
    opt.root = root;
    opt.max_ticks = max_ticks;
    opt.overrides = overrides;
    opt.devices = devices;
    Daemon d(cfg, opt);
    return d.run();
}

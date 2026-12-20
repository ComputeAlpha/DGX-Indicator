#include "daemon.h"

#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <csignal>
#include <set>
#include <vector>

#include "log.h"
#include "util.h"
#include "version.h"

namespace dgxi {

namespace {
volatile std::sig_atomic_t g_stop = 0;
volatile std::sig_atomic_t g_reload = 0;
constexpr uint64_t kRescanMs = 2000;
constexpr uint64_t kHelloRetryMs = 3000;
}  // namespace

void Daemon::request_stop() { g_stop = 1; }
void Daemon::request_reload() { g_reload = 1; }

Daemon::Daemon(Config cfg, DaemonOptions opt) : cfg_(std::move(cfg)), opt_(std::move(opt)) {
    collector_ = std::make_unique<Collector>(collector_options());
    char hn[256] = {0};
    if (cfg_.send_hostname && ::gethostname(hn, sizeof hn - 1) == 0) hostname_ = hn;
}

CollectorOptions Daemon::collector_options() const {
    CollectorOptions o;
    o.root = opt_.root;
    o.cpu_temp_path = cfg_.cpu_temp_path;
    o.disks = cfg_.disks;
    o.nvml = cfg_.gpu_nvml;
    o.amdgpu = cfg_.gpu_amdgpu;
    return o;
}

void Daemon::rescan(uint64_t now) {
    (void)now;
    // desired path -> label
    std::map<std::string, std::string> want;
    if (!cfg_.devices.empty()) {
        for (const auto& d : cfg_.devices) want[d] = "configured";
    } else {
        MatchRule rule{cfg_.match_product, cfg_.match_usb_ids};
        for (const auto& p : list_serial_ports()) {
            if (port_matches(p, rule)) want[p.dev_path] = p.product + (p.serial.empty() ? "" : " #" + p.serial);
        }
    }
    // drop links that are no longer wanted
    for (auto it = links_.begin(); it != links_.end();) {
        if (!want.count(it->first)) {
            if (it->second->is_open()) LOGI("%s: device gone", it->first.c_str());
            it->second->close();
            it = links_.erase(it);
        } else {
            ++it;
        }
    }
    // open new / reopen closed ones
    for (const auto& [path, label] : want) {
        auto& link = links_[path];
        if (!link) link = std::make_unique<DeviceLink>(path, label);
        if (link->is_open()) continue;
        if (link->open()) {
            open_failed_.erase(path);
        } else if (!open_failed_[path]) {
            open_failed_[path] = true;
            LOGW("%s: cannot open (missing, no permission or in use); will keep retrying", path.c_str());
        }
    }
}

void Daemon::tick(uint64_t now) {
    Snapshot s = collector_->sample(now);
    const Bytes metrics = encode_metrics(s, cfg_.interval_ms);
    for (auto& [path, link] : links_) {
        if (!link->is_open()) continue;
        if (!link->info() && now - link->last_hello_ms >= kHelloRetryMs) {
            link->send(DGXI_MSG_HELLO, encode_hello(cfg_.interval_ms, DGXI_HOST_VERSION_NUM, hostname_), false);
            link->last_hello_ms = now;
        }
        if (link->info() && !link->config_sent && has_device_config(cfg_)) {
            dgxi_config_t c{};
            c.brightness = cfg_.brightness;
            c.display_mode = cfg_.display_mode;
            c.rotation = cfg_.rotation;
            c.host_timeout_ms = cfg_.host_timeout_ms;
            link->send(DGXI_MSG_SET_CONFIG, encode_config(c), false);
            link->config_sent = true;
        }
        if (cfg_.require_handshake && !link->info()) continue;
        link->send(DGXI_MSG_METRICS, metrics, true);
    }
}

void Daemon::reload() {
    if (opt_.config_path.empty()) return;
    Config c;
    std::vector<std::string> errors;
    if (!load_config_file(opt_.config_path, c, errors)) {
        LOGE("reload: cannot read %s, keeping current config", opt_.config_path.c_str());
        return;
    }
    for (const auto& e : errors) LOGW("%s", e.c_str());
    for (const auto& [k, v] : opt_.overrides) {
        std::string err;
        apply_config_kv(c, k, v, err);
    }
    if (!opt_.devices.empty()) c.devices = opt_.devices;
    cfg_ = c;
    LogLevel l;
    if (log_parse_level(cfg_.log_level, l)) log_set_level(l);
    collector_ = std::make_unique<Collector>(collector_options());
    for (auto& [p, link] : links_) link->config_sent = false;
    LOGI("configuration reloaded from %s", opt_.config_path.c_str());
}

void Daemon::say_goodbye() {
    for (auto& [p, link] : links_) {
        if (link->is_open()) link->send(DGXI_MSG_GOODBYE, {}, false);
    }
    const uint64_t deadline = monotonic_ms() + 300;
    for (;;) {
        std::vector<pollfd> pfds;
        for (auto& [p, link] : links_) {
            if (link->is_open() && link->has_pending()) {
                if (!link->flush()) {
                    link->close();
                    continue;
                }
                if (link->has_pending()) pfds.push_back({link->fd(), POLLOUT, 0});
            }
        }
        const uint64_t now = monotonic_ms();
        if (pfds.empty() || now >= deadline) break;
        ::poll(pfds.data(), pfds.size(), static_cast<int>(deadline - now));
    }
    for (auto& [p, link] : links_) link->close();
}

int Daemon::run() {
    struct sigaction sa {};
    sa.sa_handler = [](int sig) {
        if (sig == SIGHUP) request_reload();
        else request_stop();
    };
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;  // no SA_RESTART: interrupt poll()
    ::sigaction(SIGINT, &sa, nullptr);
    ::sigaction(SIGTERM, &sa, nullptr);
    ::sigaction(SIGHUP, &sa, nullptr);
    std::signal(SIGPIPE, SIG_IGN);

    LOGI("dgx-indicatord %s starting: interval %u ms, devices: %s", DGXI_HOST_VERSION_STR, cfg_.interval_ms,
         cfg_.devices.empty() ? ("auto (product contains \"" + cfg_.match_product + "\")").c_str() : "configured");

    uint64_t now = monotonic_ms();
    uint64_t next_tick = now;
    uint64_t next_scan = now;
    while (!g_stop) {
        if (g_reload) {
            g_reload = 0;
            reload();
            next_scan = now;
        }
        now = monotonic_ms();
        if (now >= next_scan) {
            rescan(now);
            next_scan = now + kRescanMs;
        }
        if (now >= next_tick) {
            tick(now);
            ++ticks_;
            next_tick += cfg_.interval_ms;
            if (next_tick <= now) next_tick = now + cfg_.interval_ms;  // fell behind (suspend etc.)
        }
        // flush, then wait for I/O or the next deadline
        std::vector<pollfd> pfds;
        std::vector<DeviceLink*> owners;
        for (auto& [p, link] : links_) {
            if (!link->is_open()) continue;
            if (!link->flush()) {
                LOGW("%s: write failed, closing", p.c_str());
                link->close();
                continue;
            }
            short ev = POLLIN;
            if (link->has_pending()) ev |= POLLOUT;
            pfds.push_back({link->fd(), ev, 0});
            owners.push_back(link.get());
        }
        if (opt_.max_ticks >= 0 && ticks_ >= opt_.max_ticks) break;

        now = monotonic_ms();
        const uint64_t wake = std::min(next_tick, next_scan);
        int timeout = wake > now ? static_cast<int>(wake - now) : 0;
        int r = ::poll(pfds.data(), pfds.size(), timeout);
        if (r <= 0) continue;
        now = monotonic_ms();
        for (size_t i = 0; i < pfds.size(); ++i) {
            DeviceLink* link = owners[i];
            const short re = pfds[i].revents;
            bool ok = true;
            if (re & POLLIN) ok = link->on_readable(now);
            if (ok && (re & (POLLERR | POLLNVAL))) ok = false;
            if (ok && (re & POLLHUP) && !(re & POLLIN)) ok = false;
            if (!ok) {
                LOGW("%s: device disconnected", link->path().c_str());
                link->close();
            }
        }
    }
    LOGI("stopping");
    say_goodbye();
    return 0;
}

}  // namespace dgxi

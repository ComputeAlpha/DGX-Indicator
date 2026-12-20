#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "collector.h"
#include "config.h"
#include "device_link.h"

namespace dgxi {

struct DaemonOptions {
    std::string config_path;  // "" = none; re-read on SIGHUP
    std::string root;         // fake filesystem root (tests)
    long max_ticks = -1;      // stop after N metric ticks (tests), -1 = forever
    // Command-line overrides, re-applied on top of the file after a reload.
    std::vector<std::pair<std::string, std::string>> overrides;
    std::vector<std::string> devices;
};

class Daemon {
public:
    Daemon(Config cfg, DaemonOptions opt);
    int run();

    // async-signal-safe
    static void request_stop();
    static void request_reload();

private:
    void rescan(uint64_t now);
    void tick(uint64_t now);
    void reload();
    void say_goodbye();
    CollectorOptions collector_options() const;

    Config cfg_;
    DaemonOptions opt_;
    std::unique_ptr<Collector> collector_;
    std::map<std::string, std::unique_ptr<DeviceLink>> links_;
    std::map<std::string, bool> open_failed_;  // path -> already warned
    std::string hostname_;
    long ticks_ = 0;
};

}  // namespace dgxi

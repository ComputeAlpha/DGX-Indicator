#include "disk.h"

#include <sys/statvfs.h>

#include <algorithm>
#include <cstdlib>
#include <set>

#include "../log.h"
#include "../util.h"

namespace dgxi {

namespace {

constexpr uint64_t kSpaceRefreshMs = 10000;
constexpr uint64_t kDiscoverMs = 30000;

std::optional<DiskCollector::FsUsage> default_statfs(const std::string& mp) {
    struct statvfs st;
    if (::statvfs(mp.c_str(), &st) != 0 || st.f_blocks == 0) return std::nullopt;
    DiskCollector::FsUsage u;
    const uint64_t fr = st.f_frsize ? st.f_frsize : st.f_bsize;
    u.used_bytes = (static_cast<uint64_t>(st.f_blocks) - st.f_bfree) * fr;
    u.avail_bytes = static_cast<uint64_t>(st.f_bavail) * fr;
    return u;
}

// mountinfo escapes space, tab, newline and backslash as \ooo
std::string unescape_mount(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size()) {
            int v = 0;
            bool ok = true;
            for (int k = 1; k <= 3; ++k) {
                char c = s[i + static_cast<size_t>(k)];
                if (c < '0' || c > '7') ok = false;
                v = v * 8 + (c - '0');
            }
            if (ok) {
                out.push_back(static_cast<char>(v));
                i += 3;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

bool excluded_prefix(const std::string& n) {
    static const char* pfx[] = {"loop", "ram", "zram", "fd", "sr", "dm-", "md", "nbd", "zd"};
    for (const char* p : pfx)
        if (starts_with(n, p)) return true;
    return false;
}

}  // namespace

DiskCollector::DiskCollector(std::string root, std::vector<std::string> include, size_t max_disks,
                             StatFs statfs)
    : root_(std::move(root)),
      include_(std::move(include)),
      max_disks_(max_disks),
      statfs_(statfs ? std::move(statfs) : StatFs(default_statfs)) {}

std::vector<std::string> DiskCollector::discover() const {
    const std::string sb = root_ + "/sys/block";
    std::vector<std::string> out;
    if (!include_.empty()) {
        for (const auto& n : include_)
            if (path_exists(sb + "/" + n)) out.push_back(n);
    } else {
        for (const auto& n : list_dir(sb)) {
            if (excluded_prefix(n)) continue;
            if (!path_exists(sb + "/" + n + "/device")) continue;  // virtual device
            if (read_int(sb + "/" + n + "/removable").value_or(0) == 1) continue;
            if (read_int(sb + "/" + n + "/size").value_or(0) == 0) continue;
            out.push_back(n);
        }
    }
    if (out.size() > max_disks_) out.resize(max_disks_);
    return out;
}

std::vector<std::string> DiskCollector::device_numbers(const std::string& disk) const {
    const std::string sb = root_ + "/sys/block";
    std::vector<std::string> devs;
    std::set<std::string> seen;
    // (sysfs node dir, depth)
    std::vector<std::pair<std::string, int>> todo;
    const std::string ddir = sb + "/" + disk;
    todo.emplace_back(ddir, 0);
    for (const auto& e : list_dir(ddir)) {
        if (starts_with(e, disk) && path_exists(ddir + "/" + e + "/dev")) todo.emplace_back(ddir + "/" + e, 0);
    }
    while (!todo.empty()) {
        auto [dir, depth] = todo.back();
        todo.pop_back();
        if (auto d = read_line(dir + "/dev")) {
            if (seen.insert(*d).second) devs.push_back(*d);
        }
        if (depth >= 4) continue;
        for (const auto& h : list_dir(dir + "/holders")) todo.emplace_back(sb + "/" + h, depth + 1);
    }
    return devs;
}

void DiskCollector::refresh_space(const std::vector<std::string>& disks) {
    space_.clear();
    auto mi = read_file(root_ + "/proc/self/mountinfo");
    if (!mi) return;
    // dev "maj:min" -> mountpoint (prefer mounts of the filesystem root "/")
    std::map<std::string, std::pair<std::string, bool>> mounts;  // dev -> (mountpoint, is fs root)
    size_t pos = 0;
    while (pos < mi->size()) {
        size_t nl = mi->find('\n', pos);
        if (nl == std::string::npos) nl = mi->size();
        auto f = split_ws(std::string_view(mi->data() + pos, nl - pos));
        pos = nl + 1;
        if (f.size() < 5) continue;
        const bool is_root = f[3] == "/";
        auto it = mounts.find(f[2]);
        if (it == mounts.end() || (is_root && !it->second.second)) mounts[f[2]] = {unescape_mount(f[4]), is_root};
    }
    for (const auto& disk : disks) {
        uint64_t used = 0, total = 0;
        bool any = false;
        for (const auto& dev : device_numbers(disk)) {
            auto it = mounts.find(dev);
            if (it == mounts.end()) continue;
            if (auto u = statfs_(it->second.first)) {
                used += u->used_bytes;
                total += u->used_bytes + u->avail_bytes;
                any = true;
            }
        }
        if (any) space_[disk] = {used, total};
    }
}

void DiskCollector::sample(std::vector<DiskMetrics>& out, uint64_t now_ms) {
    if (disks_.empty() || now_ms - discover_ms_ >= kDiscoverMs || discover_ms_ == 0) {
        auto d = discover();
        if (d != disks_) {
            std::string names;
            for (const auto& n : d) names += (names.empty() ? "" : ",") + n;
            LOGI("disk: monitoring [%s]", names.c_str());
            disks_ = std::move(d);
            space_ms_ = 0;  // force refresh
        }
        discover_ms_ = now_ms ? now_ms : 1;
    }
    if (space_ms_ == 0 || now_ms - space_ms_ >= kSpaceRefreshMs) {
        refresh_space(disks_);
        space_ms_ = now_ms ? now_ms : 1;
    }

    std::map<std::string, Counters> cur;
    if (auto ds = read_file(root_ + "/proc/diskstats")) {
        size_t pos = 0;
        while (pos < ds->size()) {
            size_t nl = ds->find('\n', pos);
            if (nl == std::string::npos) nl = ds->size();
            auto f = split_ws(std::string_view(ds->data() + pos, nl - pos));
            pos = nl + 1;
            // major minor name reads rmerged rsect rms writes wmerged wsect wms inflight io_ticks ...
            if (f.size() < 13) continue;
            if (std::find(disks_.begin(), disks_.end(), f[2]) == disks_.end()) continue;
            Counters c;
            c.sectors_read = std::strtoull(f[5].c_str(), nullptr, 10);
            c.sectors_written = std::strtoull(f[9].c_str(), nullptr, 10);
            c.io_ticks_ms = std::strtoull(f[12].c_str(), nullptr, 10);
            cur[f[2]] = c;
        }
    }

    const double dt_ms = prev_ms_ && now_ms > prev_ms_ ? static_cast<double>(now_ms - prev_ms_) : 0.0;
    out.clear();
    for (const auto& name : disks_) {
        DiskMetrics m;
        m.name = name;
        auto c = cur.find(name);
        auto p = prev_.find(name);
        if (c != cur.end() && p != prev_.end() && dt_ms > 0) {
            auto d = [](uint64_t a, uint64_t b) { return a >= b ? static_cast<double>(a - b) : 0.0; };
            m.read_bps = d(c->second.sectors_read, p->second.sectors_read) * 512.0 * 1000.0 / dt_ms;
            m.write_bps = d(c->second.sectors_written, p->second.sectors_written) * 512.0 * 1000.0 / dt_ms;
            m.busy = std::min(1.0, d(c->second.io_ticks_ms, p->second.io_ticks_ms) / dt_ms);
        }
        auto s = space_.find(name);
        if (s != space_.end()) {
            m.space_used_bytes = s->second.first;
            m.space_total_bytes = s->second.second;
        }
        out.push_back(std::move(m));
    }
    prev_ = std::move(cur);
    prev_ms_ = now_ms;
}

}  // namespace dgxi

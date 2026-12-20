#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../snapshot.h"

namespace dgxi {

// /proc/diskstats + /proc/self/mountinfo + statvfs based disk collector.
// Reports whole physical disks (nvme0n1, sda, vda, mmcblk0, ...). Space usage
// is the sum over filesystems mounted from the disk, its partitions and the
// device-mapper/md devices stacked on them (LVM, LUKS, RAID).
class DiskCollector {
public:
    struct FsUsage {
        uint64_t used_bytes = 0;
        uint64_t avail_bytes = 0;  // available to unprivileged users (like df)
    };
    using StatFs = std::function<std::optional<FsUsage>(const std::string& mountpoint)>;

    // include: explicit disk names; empty = auto-detect physical disks.
    DiskCollector(std::string root = "", std::vector<std::string> include = {},
                  size_t max_disks = 8, StatFs statfs = {});

    // now_ms: monotonic time of this sample (injected for tests).
    void sample(std::vector<DiskMetrics>& out, uint64_t now_ms);

private:
    struct Counters {
        uint64_t sectors_read = 0, sectors_written = 0, io_ticks_ms = 0;
    };
    std::vector<std::string> discover() const;
    std::vector<std::string> device_numbers(const std::string& disk) const;
    void refresh_space(const std::vector<std::string>& disks);

    std::string root_;
    std::vector<std::string> include_;
    size_t max_disks_;
    StatFs statfs_;
    std::map<std::string, Counters> prev_;
    uint64_t prev_ms_ = 0;
    std::map<std::string, std::pair<uint64_t, uint64_t>> space_;  // disk -> (used, used+avail)
    uint64_t space_ms_ = 0;
    std::vector<std::string> disks_;
    uint64_t discover_ms_ = 0;
};

}  // namespace dgxi

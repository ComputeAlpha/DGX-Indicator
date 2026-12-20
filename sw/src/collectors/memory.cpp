#include "memory.h"

#include <cstdlib>
#include <map>

#include "../util.h"

namespace dgxi {

bool MemoryCollector::sample(MemoryMetrics& out) {
    auto s = read_file(root_ + "/proc/meminfo");
    if (!s) return false;
    std::map<std::string, uint64_t> kv;  // values in kB
    size_t pos = 0;
    while (pos < s->size()) {
        size_t nl = s->find('\n', pos);
        if (nl == std::string::npos) nl = s->size();
        std::string_view line(s->data() + pos, nl - pos);
        pos = nl + 1;
        size_t colon = line.find(':');
        if (colon == std::string_view::npos) continue;
        std::string key(line.substr(0, colon));
        std::string val = trim(line.substr(colon + 1));
        kv[key] = std::strtoull(val.c_str(), nullptr, 10);
    }
    auto get = [&](const char* k) -> uint64_t {
        auto it = kv.find(k);
        return it == kv.end() ? 0 : it->second;
    };
    uint64_t total = get("MemTotal");
    if (total == 0) return false;
    uint64_t avail = kv.count("MemAvailable") ? get("MemAvailable")
                                              : get("MemFree") + get("Buffers") + get("Cached");
    if (avail > total) avail = total;
    out.total_bytes = total * 1024u;
    out.used_bytes = (total - avail) * 1024u;
    uint64_t st = get("SwapTotal"), sf = get("SwapFree");
    out.swap_total_bytes = st * 1024u;
    out.swap_used_bytes = (st > sf ? st - sf : 0) * 1024u;
    return true;
}

}  // namespace dgxi

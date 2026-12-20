#pragma once

#include <string>

#include "../snapshot.h"

namespace dgxi {

// /proc/meminfo based memory collector.
class MemoryCollector {
public:
    explicit MemoryCollector(std::string root = "") : root_(std::move(root)) {}
    bool sample(MemoryMetrics& out);

private:
    std::string root_;
};

}  // namespace dgxi

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dgxi {

// Reads a whole (small, procfs/sysfs) file. nullopt if it cannot be opened.
std::optional<std::string> read_file(const std::string& path);
// First line of a file, trimmed.
std::optional<std::string> read_line(const std::string& path);
std::optional<int64_t> read_int(const std::string& path);

std::string trim(std::string_view s);
std::vector<std::string> split_ws(std::string_view s);
std::vector<std::string> split(std::string_view s, char sep);
bool starts_with(std::string_view s, std::string_view prefix);
std::string to_lower(std::string_view s);

// Lists entry names of a directory (no "." / ".."), sorted. Empty on error.
std::vector<std::string> list_dir(const std::string& path);
bool path_exists(const std::string& path);

uint64_t monotonic_ms();

}  // namespace dgxi

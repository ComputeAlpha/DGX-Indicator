#pragma once

#include <string>

namespace dgxi {

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };

void log_set_level(LogLevel l);
LogLevel log_level();
bool log_parse_level(const std::string& s, LogLevel& out);
// printf-style. Writes "<prio>message" lines to stderr: journald picks up the
// sd-daemon priority prefix when running under systemd.
void logf(LogLevel l, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

#define LOGD(...) ::dgxi::logf(::dgxi::LogLevel::Debug, __VA_ARGS__)
#define LOGI(...) ::dgxi::logf(::dgxi::LogLevel::Info, __VA_ARGS__)
#define LOGW(...) ::dgxi::logf(::dgxi::LogLevel::Warn, __VA_ARGS__)
#define LOGE(...) ::dgxi::logf(::dgxi::LogLevel::Error, __VA_ARGS__)

}  // namespace dgxi

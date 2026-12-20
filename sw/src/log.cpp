#include "log.h"

#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace dgxi {

static LogLevel g_level = LogLevel::Info;

void log_set_level(LogLevel l) { g_level = l; }
LogLevel log_level() { return g_level; }

bool log_parse_level(const std::string& s, LogLevel& out) {
    if (s == "debug") out = LogLevel::Debug;
    else if (s == "info") out = LogLevel::Info;
    else if (s == "warn" || s == "warning") out = LogLevel::Warn;
    else if (s == "error") out = LogLevel::Error;
    else return false;
    return true;
}

void logf(LogLevel l, const char* fmt, ...) {
    if (l < g_level) return;
    // sd-daemon(3) priorities: 3 err, 4 warning, 6 info, 7 debug
    static const int prio[] = {7, 6, 4, 3};
    static const char* name[] = {"debug", "info", "warn", "error"};
    static const bool journal = std::getenv("JOURNAL_STREAM") != nullptr;
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    int i = static_cast<int>(l);
    if (journal) {
        std::fprintf(stderr, "<%d>%s\n", prio[i], msg);
    } else {
        std::fprintf(stderr, "dgx-indicatord[%s]: %s\n", name[i], msg);
    }
}

}  // namespace dgxi

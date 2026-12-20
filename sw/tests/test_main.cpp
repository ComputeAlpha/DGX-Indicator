#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstring>
#include <fstream>

#include "log.h"
#include "test.h"

namespace t {

int g_failures = 0;
static std::vector<std::string> g_tmpdirs;

std::vector<Case>& registry() {
    static std::vector<Case> r;
    return r;
}

std::string tmpdir() {
    char tmpl[] = "/tmp/dgxi-test-XXXXXX";
    const char* base = std::getenv("TMPDIR");
    std::string pattern = std::string(base && *base ? base : "/tmp") + "/dgxi-test-XXXXXX";
    std::vector<char> buf(pattern.begin(), pattern.end());
    buf.push_back(0);
    char* d = ::mkdtemp(buf.data());
    if (!d) d = ::mkdtemp(tmpl);
    g_tmpdirs.push_back(d);
    return d;
}

void mkdirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') ::mkdir(path.substr(0, i).c_str(), 0755);
    }
}

void write_file(const std::string& path, const std::string& content) {
    mkdirs(path.substr(0, path.rfind('/')));
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << content;
}

void symlink_to(const std::string& target, const std::string& link) {
    mkdirs(link.substr(0, link.rfind('/')));
    ::unlink(link.c_str());
    if (::symlink(target.c_str(), link.c_str()) != 0) std::perror("symlink");
}

}  // namespace t

int main(int argc, char** argv) {
    dgxi::log_set_level(dgxi::LogLevel::Error);
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0, failed = 0;
    for (const auto& c : t::registry()) {
        if (filter && !std::strstr(c.name, filter)) continue;
        int before = t::g_failures;
        c.fn();
        ++run;
        bool ok = t::g_failures == before;
        if (!ok) ++failed;
        std::printf("[%s] %s\n", ok ? " OK " : "FAIL", c.name);
    }
    for (const auto& d : t::g_tmpdirs) {
        std::string cmd = "rm -rf '" + d + "'";
        if (std::system(cmd.c_str()) != 0) std::fprintf(stderr, "cleanup of %s failed\n", d.c_str());
    }
    std::printf("%d/%d test cases passed\n", run - failed, run);
    return failed ? 1 : 0;
}

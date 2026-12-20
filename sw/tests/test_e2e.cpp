// End-to-end test: runs the real dgx-indicatord binary against a fake device
// on a pseudo-terminal and checks the full conversation.
//
//   usage: dgxi_e2e_test <path-to-dgx-indicatord>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "fake_device.h"

using namespace dgxi;

static int failures = 0;
#define EXPECT(c)                                                             \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "  %s:%d: EXPECT(%s)\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

static pid_t spawn(const std::string& bin, const std::vector<std::string>& args) {
    pid_t pid = ::fork();
    if (pid == 0) {
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(bin.c_str()));
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execv(bin.c_str(), argv.data());
        std::perror("execv");
        ::_exit(127);
    }
    return pid;
}

// Pumps the device until the daemon exits (or timeout). Returns exit status.
static int run_until_exit(FakeDevice& dev, pid_t pid, int timeout_ms, bool send_term_after_metrics = false,
                          unsigned term_after = 0) {
    int status = -1;
    bool termed = false;
    for (int waited = 0; waited < timeout_ms; waited += 20) {
        dev.pump(20);
        if (send_term_after_metrics && !termed && dev.metrics >= term_after) {
            ::kill(pid, SIGTERM);
            termed = true;
        }
        pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid) {
            for (int i = 0; i < 10; ++i) dev.pump(20);  // drain GOODBYE
            return status;
        }
    }
    ::kill(pid, SIGKILL);
    ::waitpid(pid, &status, 0);
    std::fprintf(stderr, "  daemon timed out\n");
    ++failures;
    return -1;
}

static void scenario_handshake_config_metrics(const std::string& bin) {
    std::printf("scenario: handshake + config + metrics + goodbye\n");
    FakeDevice dev(DGXI_BOARD_LITE_25, true);
    std::string path;
    EXPECT(dev.open(path));
    pid_t pid = spawn(bin, {"--config", "/dev/null", "--device", path, "--interval-ms", "100", "--max-ticks", "12",
                            "--set", "brightness=100", "--set", "rotate=180", "--log-level", "warn"});
    int st = run_until_exit(dev, pid, 15000);
    EXPECT(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    EXPECT(dev.hellos == 1);  // answered, so no retry
    EXPECT(dev.last_hello.proto_version == DGXI_PROTO_VERSION);
    EXPECT(dev.last_hello.interval_ms == 100);
    EXPECT(dev.configs == 1);
    EXPECT(dev.last_config.brightness == 100);
    EXPECT(dev.last_config.rotation == 1);
    EXPECT(dev.last_config.display_mode == DGXI_MODE_KEEP);
    EXPECT(dev.metrics >= 11 && dev.metrics <= 12);
    EXPECT(dev.goodbyes == 1);
    EXPECT(dev.bad_frames == 0);
    EXPECT(dev.unknown == 0);
    const auto& m = dev.last_metrics;
    EXPECT(m.has_cpu && m.has_mem);
    EXPECT(m.hdr.interval_ms == 100);
    EXPECT(m.hdr.flags == 0);
    EXPECT(m.cpu.core_count > 0 && m.cores.size() == m.cpu.core_count);
    EXPECT(m.cpu.util <= 10000);
    EXPECT(m.mem.total_mib > 0 && m.mem.used_mib <= m.mem.total_mib);
    EXPECT(m.unknown_sections == 0);
    std::printf("  hellos=%u configs=%u metrics=%u goodbyes=%u cores=%u gpus=%zu disks=%zu\n", dev.hellos,
                dev.configs, dev.metrics, dev.goodbyes, m.cpu.core_count, m.gpus.size(), m.disks.size());
}

static void scenario_silent_firmware(const std::string& bin, bool require_handshake) {
    std::printf("scenario: firmware without HELLO support, require_handshake=%d\n", require_handshake);
    FakeDevice dev(DGXI_BOARD_MATRIX_80X8, false);
    std::string path;
    EXPECT(dev.open(path));
    pid_t pid = spawn(bin, {"--config", "/dev/null", "-d", path, "-i", "100", "--max-ticks", "40", "-s",
                            std::string("require_handshake=") + (require_handshake ? "true" : "false"), "-s",
                            "brightness=10", "-l", "error"});
    int st = run_until_exit(dev, pid, 15000);
    EXPECT(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    EXPECT(dev.hellos >= 2);   // retried every 3 s over ~4 s
    EXPECT(dev.configs == 0);  // config only after DEVICE_INFO
    if (require_handshake) EXPECT(dev.metrics == 0);
    else EXPECT(dev.metrics >= 30);
    EXPECT(dev.goodbyes == 1);
    EXPECT(dev.bad_frames == 0);
}

static void scenario_sigterm(const std::string& bin) {
    std::printf("scenario: SIGTERM -> GOODBYE\n");
    FakeDevice dev(DGXI_BOARD_MATRIX_80X8, true);
    std::string path;
    EXPECT(dev.open(path));
    pid_t pid = spawn(bin, {"--config", "/dev/null", "-d", path, "-i", "100", "-l", "error"});
    int st = run_until_exit(dev, pid, 15000, true, 5);
    EXPECT(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    EXPECT(dev.goodbyes == 1);
    EXPECT(dev.configs == 0);  // nothing configured
}

static void scenario_port_lock(const std::string& bin) {
    std::printf("scenario: second daemon cannot steal the port\n");
    FakeDevice dev(DGXI_BOARD_LITE_25, true);
    std::string path;
    EXPECT(dev.open(path));
    pid_t a = spawn(bin, {"--config", "/dev/null", "-d", path, "-i", "100", "--max-ticks", "20", "-l", "error"});
    ::usleep(300 * 1000);
    pid_t b = spawn(bin, {"--config", "/dev/null", "-d", path, "-i", "100", "--max-ticks", "5", "-l", "error"});
    int st_b = run_until_exit(dev, b, 15000);
    int st_a = run_until_exit(dev, a, 15000);
    EXPECT(WIFEXITED(st_a) && WIFEXITED(st_b));
    EXPECT(dev.hellos == 1);  // only daemon A talked to the device
    EXPECT(dev.goodbyes == 1);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <dgx-indicatord>\n", argv[0]);
        return 2;
    }
    std::string bin = argv[1];
    scenario_handshake_config_metrics(bin);
    scenario_silent_firmware(bin, false);
    scenario_silent_firmware(bin, true);
    scenario_sigterm(bin);
    scenario_port_lock(bin);
    std::printf("e2e: %s (%d failure%s)\n", failures ? "FAIL" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}

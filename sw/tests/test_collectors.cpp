// Collector tests against synthetic /proc and /sys trees.
#include "collectors/cpu.h"
#include "collectors/disk.h"
#include "collectors/gpu.h"
#include "collectors/memory.h"
#include "serial.h"
#include "test.h"

using namespace dgxi;

TEST(cpu_utilisation_per_core_temp_freq) {
    std::string r = t::tmpdir();
    t::write_file(r + "/proc/stat",
                  "cpu  100 0 100 800 0 0 0 0 0 0\n"
                  "cpu0 50 0 50 400 0 0 0 0 0 0\n"
                  "cpu1 50 0 50 400 0 0 0 0 0 0\n"
                  "cpu3 0 0 0 0 0 0 0 0 0 0\n"
                  "intr 12345\nctxt 999\n");
    t::write_file(r + "/proc/loadavg", "1.50 1.00 0.50 2/300 4242\n");
    t::write_file(r + "/sys/class/hwmon/hwmon0/name", "nvme\n");
    t::write_file(r + "/sys/class/hwmon/hwmon0/temp1_input", "30000\n");
    t::write_file(r + "/sys/class/hwmon/hwmon1/name", "k10temp\n");
    t::write_file(r + "/sys/class/hwmon/hwmon1/temp1_label", "Tctl\n");
    t::write_file(r + "/sys/class/hwmon/hwmon1/temp1_input", "45500\n");
    t::write_file(r + "/sys/class/hwmon/hwmon1/temp3_label", "Tccd1\n");
    t::write_file(r + "/sys/class/hwmon/hwmon1/temp3_input", "40000\n");
    t::write_file(r + "/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", "3000000\n");
    t::write_file(r + "/sys/devices/system/cpu/cpu1/cpufreq/scaling_cur_freq", "2000000\n");

    CpuCollector c(r);
    CHECK_STR(c.temp_source(), r + "/sys/class/hwmon/hwmon1/temp1_input");
    CpuMetrics m;
    CHECK(c.sample(m));
    CHECK_NEAR(m.util, 0.0, 1e-9);  // first sample
    CHECK_EQ(m.cores.size(), size_t{4});

    // +100 busy (user), +100 idle, +0 iowait on cpu0 only; +200 iowait on cpu1
    t::write_file(r + "/proc/stat",
                  "cpu  200 0 100 900 200 0 0 0 0 0\n"
                  "cpu0 150 0 50 500 0 0 0 0 0 0\n"
                  "cpu1 50 0 50 400 200 0 0 0 0 0\n"
                  "cpu3 0 0 0 0 0 0 0 0 0 0\n");
    CHECK(c.sample(m));
    // total delta = 100 + 100 + 200 = 400, idle(+iowait) delta = 300 -> 25 %
    CHECK_NEAR(m.util, 0.25, 1e-9);
    CHECK_NEAR(m.iowait, 0.5, 1e-9);
    CHECK_EQ(m.cores.size(), size_t{4});
    CHECK(m.cores[0].has_value() && *m.cores[0] > 0.49 && *m.cores[0] < 0.51);
    CHECK(m.cores[1].has_value() && *m.cores[1] < 1e-9);  // iowait counts as idle
    CHECK(!m.cores[2].has_value());                       // offline
    CHECK(m.cores[3].has_value() && *m.cores[3] == 0.0);  // no ticks: 0
    CHECK(m.temp_c && *m.temp_c == 45.5);
    CHECK(m.freq_mhz && *m.freq_mhz == 2500.0);
    CHECK_NEAR(m.load1, 1.5, 1e-9);
}

TEST(cpu_temp_intel_package_and_thermal_zone_fallback) {
    std::string r = t::tmpdir();
    t::write_file(r + "/proc/stat", "cpu 1 1 1 1 0 0 0 0\ncpu0 1 1 1 1 0 0 0 0\n");
    t::write_file(r + "/sys/class/hwmon/hwmon2/name", "coretemp\n");
    t::write_file(r + "/sys/class/hwmon/hwmon2/temp1_label", "Core 0\n");
    t::write_file(r + "/sys/class/hwmon/hwmon2/temp1_input", "41000\n");
    t::write_file(r + "/sys/class/hwmon/hwmon2/temp2_label", "Package id 0\n");
    t::write_file(r + "/sys/class/hwmon/hwmon2/temp2_input", "52000\n");
    CpuCollector c(r);
    CHECK_STR(c.temp_source(), r + "/sys/class/hwmon/hwmon2/temp2_input");

    std::string r2 = t::tmpdir();
    t::write_file(r2 + "/proc/stat", "cpu 1 1 1 1 0 0 0 0\n");
    t::write_file(r2 + "/sys/class/thermal/thermal_zone0/type", "acpitz\n");
    t::write_file(r2 + "/sys/class/thermal/thermal_zone0/temp", "27800\n");
    t::write_file(r2 + "/sys/class/thermal/thermal_zone1/type", "cpu-thermal\n");
    t::write_file(r2 + "/sys/class/thermal/thermal_zone1/temp", "48000\n");
    CpuCollector c2(r2);
    CHECK_STR(c2.temp_source(), r2 + "/sys/class/thermal/thermal_zone1/temp");
    CpuMetrics m;
    c2.sample(m);
    CHECK(m.temp_c && *m.temp_c == 48.0);
    CHECK(!m.freq_mhz);

    std::string r3 = t::tmpdir();
    t::write_file(r3 + "/proc/stat", "cpu 1 1 1 1 0 0 0 0\n");
    CpuCollector c3(r3);
    CHECK(c3.temp_source().empty());
    CpuCollector c4(r3, "/custom/temp");
    CHECK_STR(c4.temp_source(), "/custom/temp");
}

TEST(memory_meminfo) {
    std::string r = t::tmpdir();
    t::write_file(r + "/proc/meminfo",
                  "MemTotal:       16384000 kB\n"
                  "MemFree:         1000000 kB\n"
                  "MemAvailable:    4096000 kB\n"
                  "Buffers:          100000 kB\n"
                  "Cached:          2000000 kB\n"
                  "SwapTotal:       2000000 kB\n"
                  "SwapFree:        1500000 kB\n");
    MemoryCollector c(r);
    MemoryMetrics m;
    CHECK(c.sample(m));
    CHECK_EQ(m.total_bytes, 16384000ull * 1024);
    CHECK_EQ(m.used_bytes, (16384000ull - 4096000ull) * 1024);
    CHECK_EQ(m.swap_used_bytes, 500000ull * 1024);

    // old kernels without MemAvailable
    t::write_file(r + "/proc/meminfo", "MemTotal: 1000 kB\nMemFree: 100 kB\nBuffers: 50 kB\nCached: 250 kB\n");
    CHECK(c.sample(m));
    CHECK_EQ(m.used_bytes, 600ull * 1024);
    CHECK_EQ(m.swap_total_bytes, 0ull);

    t::write_file(r + "/proc/meminfo", "garbage\n");
    CHECK(!c.sample(m));
}

static void make_block(const std::string& r, const std::string& name, const std::string& dev, bool physical,
                       int removable = 0) {
    const std::string b = r + "/sys/block/" + name;
    t::write_file(b + "/dev", dev + "\n");
    t::write_file(b + "/size", "1000000\n");
    t::write_file(b + "/removable", std::to_string(removable) + "\n");
    if (physical) t::mkdirs(b + "/device");
}

TEST(disk_rates_busy_and_space_with_lvm) {
    std::string r = t::tmpdir();
    make_block(r, "nvme0n1", "259:0", true);
    t::write_file(r + "/sys/block/nvme0n1/nvme0n1p1/dev", "259:1\n");
    t::write_file(r + "/sys/block/nvme0n1/nvme0n1p2/dev", "259:2\n");
    t::mkdirs(r + "/sys/block/nvme0n1/nvme0n1p2/holders/dm-0");
    make_block(r, "dm-0", "253:0", false);
    make_block(r, "sda", "8:0", true);
    make_block(r, "sdb", "8:16", true, 1);  // removable -> excluded
    make_block(r, "loop0", "7:0", false);
    make_block(r, "zram0", "252:0", true);

    t::write_file(r + "/proc/self/mountinfo",
                  "22 1 253:0 / / rw,relatime shared:1 - ext4 /dev/mapper/vg-root rw\n"
                  "23 22 259:1 / /boot\\040efi rw,relatime shared:2 - vfat /dev/nvme0n1p1 rw\n"
                  "24 22 253:0 /var/lib/x /srv/bind rw - ext4 /dev/mapper/vg-root rw\n"
                  "25 22 0:5 / /proc rw - proc proc rw\n");
    std::vector<std::string> statted;
    auto statfs = [&](const std::string& mp) -> std::optional<DiskCollector::FsUsage> {
        statted.push_back(mp);
        if (mp == "/") return DiskCollector::FsUsage{300ull << 30, 600ull << 30};
        if (mp == "/boot efi") return DiskCollector::FsUsage{100ull << 20, 412ull << 20};
        return std::nullopt;
    };
    t::write_file(r + "/proc/diskstats",
                  " 259 0 nvme0n1 100 0 2000 50 200 0 4000 80 0 100 130 0 0 0 0\n"
                  " 259 1 nvme0n1p1 1 0 2 0 0 0 0 0 0 1 1 0 0 0 0\n"
                  "   8 0 sda 10 0 100 5 0 0 0 0 0 10 5\n"
                  "   7 0 loop0 1 0 1 0 0 0 0 0 0 0 0\n");
    DiskCollector c(r, {}, 8, statfs);
    std::vector<DiskMetrics> out;
    c.sample(out, 10000);
    CHECK_EQ(out.size(), size_t{2});
    if (out.size() != 2) return;
    CHECK_STR(out[0].name, "nvme0n1");
    CHECK_STR(out[1].name, "sda");
    CHECK_NEAR(out[0].busy, 0.0, 1e-9);  // first sample

    t::write_file(r + "/proc/diskstats",
                  " 259 0 nvme0n1 200 0 4048 60 300 0 6048 90 0 600 700 0 0 0 0\n"
                  "   8 0 sda 10 0 100 5 0 0 0 0 0 10 5\n");
    c.sample(out, 11000);  // dt = 1000 ms
    CHECK_NEAR(out[0].read_bps, 2048.0 * 512.0, 1e-6);
    CHECK_NEAR(out[0].write_bps, 2048.0 * 512.0, 1e-6);
    CHECK_NEAR(out[0].busy, 0.5, 1e-9);
    CHECK(out[0].space_total_bytes.has_value());
    if (out[0].space_total_bytes) {
        CHECK_EQ(*out[0].space_used_bytes, (300ull << 30) + (100ull << 20));
        CHECK_EQ(*out[0].space_total_bytes, (900ull << 30) + (512ull << 20));
    }
    CHECK(!out[1].space_total_bytes.has_value());  // sda not mounted
    CHECK_NEAR(out[1].busy, 0.0, 1e-9);
    // "/" chosen over the bind mount for 253:0
    for (const auto& mp : statted) CHECK(mp != "/srv/bind");

    // explicit include list + busy clamps at 100 %
    DiskCollector c2(r, {"sda", "missing"}, 8, statfs);
    c2.sample(out, 1);
    CHECK_EQ(out.size(), size_t{1});
    t::write_file(r + "/proc/diskstats", "   8 0 sda 10 0 100 5 0 0 0 0 0 5000 5\n");
    c2.sample(out, 1001);
    CHECK_NEAR(out[0].busy, 1.0, 1e-9);
}

TEST(amdgpu_sysfs) {
    std::string r = t::tmpdir();
    const std::string d = r + "/sys/class/drm/card1/device";
    t::write_file(d + "/vendor", "0x1002\n");
    t::write_file(d + "/gpu_busy_percent", "37\n");
    t::write_file(d + "/mem_info_vram_total", std::to_string(24ull << 30) + "\n");
    t::write_file(d + "/mem_info_vram_used", std::to_string(6ull << 30) + "\n");
    t::write_file(d + "/hwmon/hwmon5/temp1_input", "65000\n");
    t::write_file(d + "/hwmon/hwmon5/power1_average", "215000000\n");
    t::write_file(d + "/hwmon/hwmon5/power1_cap", "300000000\n");
    t::write_file(d + "/product_name", "Radeon PRO W7900\n");
    t::write_file(r + "/sys/class/drm/card1-DP-1/device/vendor", "0x1002\n");
    t::write_file(r + "/sys/class/drm/card0/device/vendor", "0x10de\n");
    t::write_file(r + "/sys/class/drm/card0/device/gpu_busy_percent", "99\n");
    AmdgpuBackend b(r);
    std::vector<GpuMetrics> out;
    b.sample(out);
    CHECK_EQ(out.size(), size_t{1});
    if (out.empty()) return;
    CHECK(out[0].vendor == GpuVendor::Amd);
    CHECK_STR(out[0].name, "Radeon PRO W7900");
    CHECK_NEAR(out[0].util, 0.37, 1e-9);
    CHECK(*out[0].mem_used_bytes == (6ull << 30));
    CHECK(out[0].temp_c && *out[0].temp_c == 65.0);
    CHECK(out[0].power_w && *out[0].power_w == 215.0);
    CHECK(out[0].power_limit_w && *out[0].power_limit_w == 300.0);
}

TEST(serial_discovery_matches_usb_descriptor_only) {
    std::string r = t::tmpdir();
    auto usbdev = [&](const std::string& dir, const std::string& vid, const std::string& pid,
                      const std::string& product) {
        t::write_file(dir + "/idVendor", vid + "\n");
        t::write_file(dir + "/idProduct", pid + "\n");
        t::write_file(dir + "/product", product + "\n");
        t::write_file(dir + "/manufacturer", "Maker\n");
        t::write_file(dir + "/serial", "ABC123\n");
        t::mkdirs(dir + "/" + dir.substr(dir.rfind('/') + 1) + ":1.0");
    };
    const std::string u = r + "/sys/devices/pci0000:00/usb1";
    usbdev(u + "/1-1", "2e8a", "000A", "DGX Indicator Lite");
    usbdev(u + "/1-2", "2e8a", "0009", "AgentIndicator_v3");
    usbdev(u + "/1-3", "0955", "7020", "Linux for Tegra");
    t::symlink_to(u + "/1-1/1-1:1.0", r + "/sys/class/tty/ttyACM0/device");
    t::symlink_to(u + "/1-2/1-2:1.0", r + "/sys/class/tty/ttyACM1/device");
    t::symlink_to(u + "/1-3/1-3:1.0", r + "/sys/class/tty/ttyACM2/device");
    t::mkdirs(r + "/sys/class/tty/ttyS0");
    auto ports = list_serial_ports(r);
    CHECK_EQ(ports.size(), size_t{3});
    if (ports.size() != 3) return;
    CHECK_STR(ports[0].dev_path, "/dev/ttyACM0");
    CHECK_STR(ports[0].vid, "2e8a");
    CHECK_STR(ports[0].pid, "000a");
    CHECK_STR(ports[0].product, "DGX Indicator Lite");
    CHECK_STR(ports[0].serial, "ABC123");

    MatchRule rule{"DGX Indicator", {}};
    CHECK(port_matches(ports[0], rule));
    CHECK(!port_matches(ports[1], rule));  // other Pico device, same VID
    CHECK(!port_matches(ports[2], rule));  // Jetson console must never be touched
    MatchRule by_id{"", {"2E8A:0009"}};
    CHECK(!port_matches(ports[0], by_id));
    CHECK(port_matches(ports[1], by_id));
    MatchRule none{"", {}};
    CHECK(!port_matches(ports[0], none));
}

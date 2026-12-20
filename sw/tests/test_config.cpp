#include "config.h"
#include "test.h"

using namespace dgxi;

TEST(config_file_parsing) {
    std::string d = t::tmpdir();
    t::write_file(d + "/c.conf",
                  "# comment\n"
                  "interval_ms = 250   # trailing comment\n"
                  "devices = /dev/serial/by-id/usb-A, /dev/ttyACM5\n"
                  "match_usb_ids = 2E8A:000A\n"
                  "brightness = 64\n"
                  "display_mode = text\n"
                  "rotate = 180\n"
                  "disks = nvme0n1,nvme1n1\n"
                  "gpu = nvml\n"
                  "send_hostname = no\n"
                  "bogus = 1\n"
                  "no equals sign\n"
                  "interval_ms = 5\n");
    Config c;
    std::vector<std::string> errors;
    CHECK(load_config_file(d + "/c.conf", c, errors));
    CHECK_EQ(errors.size(), size_t{3});
    CHECK_EQ(c.interval_ms, 250);  // invalid later value ignored
    CHECK_EQ(c.devices.size(), size_t{2});
    CHECK_STR(c.devices[1], "/dev/ttyACM5");
    CHECK_EQ(c.match_usb_ids.size(), size_t{1});
    CHECK_STR(c.match_usb_ids[0], "2e8a:000a");
    CHECK_EQ(c.brightness, 64);
    CHECK_EQ(c.display_mode, DGXI_MODE_TEXT);
    CHECK_EQ(c.rotation, 1);
    CHECK_EQ(c.disks.size(), size_t{2});
    CHECK(c.gpu_nvml && !c.gpu_amdgpu);
    CHECK(!c.send_hostname);
    CHECK(has_device_config(c));
    CHECK(!load_config_file(d + "/missing.conf", c, errors));
}

TEST(config_defaults_and_keys) {
    Config c;
    CHECK(!has_device_config(c));
    CHECK(c.devices.empty());
    CHECK_STR(c.match_product, "DGX Indicator");
    std::string err;
    CHECK(apply_config_kv(c, "devices", "auto", err));
    CHECK(c.devices.empty());
    CHECK(apply_config_kv(c, "gpu", "none", err));
    CHECK(!c.gpu_nvml && !c.gpu_amdgpu);
    CHECK(apply_config_kv(c, "gpu", "auto", err));
    CHECK(c.gpu_nvml && c.gpu_amdgpu);
    CHECK(!apply_config_kv(c, "gpu", "intel", err));
    CHECK(!apply_config_kv(c, "brightness", "255", err));  // 255 is the 'keep' sentinel
    CHECK(apply_config_kv(c, "brightness", "default", err));
    CHECK_EQ(c.brightness, 0xFF);
    CHECK(!apply_config_kv(c, "rotate", "90", err));
    CHECK(apply_config_kv(c, "log_level", "DEBUG", err));
    CHECK_STR(c.log_level, "debug");
}

# DGX-Indicator host software

`dgx-indicatord` is a small C++17 daemon (no dependencies beyond libc and libstdc++).
It samples **CPU, RAM, SSD and GPU utilisation** and streams it over USB CDC serial
to every connected DGX-Indicator display: the 25-LED *lite* bar and the 80×8
*matrix* both receive the **same payload**. The firmware decides how to draw it.

* Linux **amd64** and **arm64**: x86 workstations, DGX Spark (GB10, unified memory),
  DGX Station.
* Lightweight. It is one thread and wakes only at the update interval (500 ms by
  default), reading procfs and sysfs files. One sample costs about 3 ms of CPU.
  Running under systemd it is capped at 64 MB of memory and runs as an unprivileged
  `DynamicUser`.
* NVIDIA GPUs through NVML, loaded at runtime (`dlopen`), so there is no CUDA or
  driver build dependency and it works on machines without NVIDIA. AMD GPUs come
  from amdgpu sysfs.
* Safe auto-discovery. It only opens serial ports whose USB product string
  contains `DGX Indicator`, and never probes other devices (other Pico gadgets,
  Jetson consoles, …).
* Hot-plug and multiple displays at once. Reconnects automatically. `SIGHUP`
  reloads the config. On stop it sends GOODBYE so the display can idle.

## Layout

```
sw/
├── protocol/              ← firmware contract (copy into the firmware as-is)
│   ├── PROTOCOL.md        wire spec, session flow, firmware guide, presentation hints
│   ├── dgxi_protocol.h    packed structs, ids, units, limits (single source of truth)
│   ├── dgxi_codec.[ch]    COBS + CRC-16 + stream decoder + section iterator (C11, no malloc)
│   ├── vectors/           golden wire frames (.bin/.hex) + decoded values
│   └── tests/test_protocol.c   firmware-style C acceptance test
├── src/                   daemon: collectors/, serializer, serial, device link, daemon loop
├── tools/                 dgxi-sim (fake device on a pty) + reference decoder
├── tests/                 unit tests, golden-vector test, end-to-end test
├── packaging/             systemd unit, udev rule, default config, Debian scripts
└── scripts/               build / test / install / uninstall / package
```

## Build and test

```bash
sudo apt install build-essential cmake      # g++ >= 9, cmake >= 3.16
scripts/run-tests.sh                        # build + unit + C protocol + end-to-end tests
```

## Install

From source, as a systemd service (amd64 or arm64):

```bash
scripts/install.sh            # /usr/local/bin/dgx-indicatord, unit, udev rule, /etc config
journalctl -u dgx-indicator -f
scripts/uninstall.sh [--purge]
```

Or as a Debian package (the right choice for DGX OS):

```bash
scripts/package-deb.sh                  # native arch  -> dist/dgx-indicator_0.1.0_<arch>.deb
scripts/package-deb.sh --arch arm64     # DGX Spark/Station package built on an x86 box (docker + qemu)
scripts/package-deb.sh --image ubuntu:22.04   # older glibc (the default image is 24.04 = DGX OS 7)
sudo apt install ./dist/dgx-indicator_0.1.0_arm64.deb
```

## Usage

```bash
dgx-indicatord --dump            # one sample as JSON: check what is detected on this machine
dgx-indicatord --list            # serial ports and whether they match a display
dgx-indicatord -d /dev/ttyACM3   # explicit device, no USB matching
dgx-indicatord --set interval_ms=250 --set brightness=60 -l debug
```

All settings are in `/etc/dgx-indicator/dgx-indicator.conf` (documented inline):
update interval, device selection, brightness, display mode and rotation pushed to
the device, the disk list, GPU backends, a CPU temperature override, and whether the
hostname is sent. Apply changes with `sudo systemctl reload dgx-indicator`.

## Developing without hardware

```bash
build/dgxi-sim --board lite        # prints /dev/pts/N and renders the 25-LED bar in the terminal
build/dgx-indicatord --config /dev/null -d /dev/pts/N
build/dgxi-sim --board matrix --no-hello   # emulate early firmware that ignores HELLO
```

## What is measured

| Metric | Source |
|---|---|
| CPU total / per-core / iowait | `/proc/stat` deltas |
| CPU temperature | hwmon `k10temp` Tctl, `coretemp` package, `cpu_thermal`; then thermal zones (`x86_pkg_temp`, `cpu-thermal`, …, `acpitz`); or `cpu_temp_path` |
| CPU frequency, load | `cpufreq/scaling_cur_freq`, `/proc/loadavg` |
| RAM, swap | `/proc/meminfo` (used = total − MemAvailable) |
| SSD busy %, read/write | `/proc/diskstats` (io_ticks, sectors) |
| SSD space | `/proc/self/mountinfo` + `statvfs`, including partitions and LVM/LUKS/md holders |
| NVIDIA GPU | NVML: utilisation, memory, temperature, power, limit. GB10 "Not Supported" memory → flagged unified, mirrors system RAM |
| AMD GPU | `/sys/class/drm/card*/device` (`gpu_busy_percent`, `mem_info_vram_*`, hwmon) |

## Not verified yet

DGX Spark and DGX Station hardware are not available, so everything about them is
based on the documented platform behaviour: NVML on GB10 reporting memory as "Not
Supported", and which hwmon / thermal-zone names exist on Grace. Run
`dgx-indicatord --dump` on the machine. If the CPU temperature shows `null`, find the
right sensor under `/sys/class/hwmon` or `/sys/class/thermal` and set
`cpu_temp_path`.

# DGX-Indicator Host ↔ Device Protocol, v1

This is the contract between the host daemon (`dgx-indicatord`) and the firmware of
**both** boards:

| Board | Pixels | MCU | `board_type` |
|---|---|---|---|
| `indicator_lite_v1_25LX` | 25 × 1 (XL-2020) | RP2354A | `DGXI_BOARD_LITE_25` = 1 |
| `indicator_v1_640LX` | 80 × 8 (WS2812B-1010) | RP2354B | `DGXI_BOARD_MATRIX_80X8` = 2 |

The host sends **the same telemetry to every board**. It never sends pixels, colours,
or layout. Each firmware decides how to present the numbers: fills and dots on the
25-LED bar, text and bars on the matrix.

**The source of truth is [`dgxi_protocol.h`](dgxi_protocol.h)** (structs and constants).
The codec is [`dgxi_codec.h`](dgxi_codec.h) / [`dgxi_codec.c`](dgxi_codec.c) (COBS, CRC,
stream decoder, section iterator). Both are plain C11 with no `malloc` and no
dependencies. Copy them into the firmware unchanged; the host compiles the same files.
If this document and the header disagree, the header wins, and that is a bug in this
document.

---

## 1. Transport

* USB Full-Speed **CDC-ACM** (TinyUSB in the Pico SDK). The baud rate is ignored.
* The host asserts **DTR/RTS** on open. The firmware should read data whether or
  not DTR is set: use `tud_cdc_available()`, not `tud_cdc_connected()`, to gate reads.
* **USB descriptors the host relies on** (auto-discovery never opens any other port):

  | Descriptor | Value |
  |---|---|
  | `iProduct` | must contain **`DGX Indicator`**: `"DGX Indicator Lite"`, `"DGX Indicator 640"` |
  | `iManufacturer` | `"DGX-Indicator"` |
  | `iSerialNumber` | unique per board: RP2350 chip ID as 16 hex chars (`pico_get_unique_board_id_string`) |
  | VID:PID | `2E8A:000A` (Raspberry Pi, Pico SDK CDC default) during development. Get a dedicated PID before shipping. |

  Matching on `iProduct` lets the daemon share a machine with other RP2350 gadgets
  (same VID) and with things like Jetson serial consoles without ever writing to them.
  The udev rule (`70-dgx-indicator.rules`) uses the same match to stop ModemManager
  probing the port and to create `/dev/dgx-indicator-<serial>`.

## 2. Framing

```
wire  = COBS( header[8] | payload[len] | crc16[2] ) | 0x00
```

* **Byte order:** every multi-byte integer is **little-endian**. All structs are packed.
* **COBS:** canonical Consistent Overhead Byte Stuffing. `0x00` only ever appears as the
  frame delimiter.
* **CRC:** CRC-16/CCITT-FALSE (poly `0x1021`, init `0xFFFF`, no reflection, xorout `0`)
  over header + payload, stored little-endian. Check value: `crc("123456789") = 0x29B1`.
* **Header** (`dgxi_frame_hdr_t`, 8 bytes):

  | Off | Type | Field | Notes |
  |---|---|---|---|
  | 0 | u8 | `version` | `DGXI_PROTO_VERSION` = 1; frames with another value are dropped |
  | 1 | u8 | `type` | `dgxi_msg_type_t` |
  | 2 | u8 | `flags` | reserved, 0 |
  | 3 | u8 | `reserved` | 0 |
  | 4 | u16 | `seq` | sender's own counter, +1 per frame, wraps |
  | 6 | u16 | `len` | payload bytes, ≤ `DGXI_MAX_PAYLOAD` (1024) |

* **Limits:** payload ≤ 1024 B, so a wire frame is ≤ `DGXI_MAX_WIRE_FRAME` (1040 B).
  `dgxi_decoder_t` takes about 2.1 KB of RAM.
* **Errors and resync:** a receiver drops any frame with bad COBS, bad CRC, a wrong
  `len` or a wrong version, then resyncs at the next `0x00`. Empty frames (two
  `0x00` in a row) are ignored. The host sends one `0x00` right after opening the port,
  to flush whatever half-frame the device was holding.

## 3. Session

```
 host                                   device
  | open port, DTR=1                       |
  |-- 0x00 ------------------------------->|  (resync)
  |-- HELLO -------------------------------->|
  |<----------------------- DEVICE_INFO -----|  answer EVERY HELLO, at any time
  |-- SET_CONFIG (only if configured) ---->|
  |<------------------------------- ACK -----|
  |-- METRICS ------------------------------>|  every interval_ms (default 500 ms)
  |-- METRICS ------------------------------>|
  |   ...                                  |
  |-- GOODBYE ------------------------------>|  daemon stopping -> device goes idle
```

* The host repeats HELLO every 3 s until it gets DEVICE_INFO. It sends METRICS
  without waiting for the handshake unless `require_handshake = true`. So the
  firmware **must render METRICS even if it never saw a HELLO** (for example after a
  host daemon restart, or when early firmware ignores HELLO).
* **Host-gone detection:** if no METRICS arrives for
  `max(4 × interval_ms, 2000 ms)` (or `host_timeout_ms` from SET_CONFIG, if non-zero),
  the device shows its idle or "no host" state. Do the same immediately on GOODBYE.
* SET_CONFIG is sent once per connection, after DEVICE_INFO, and again after
  `systemctl reload`. Keep the settings in RAM. Persisting them to flash is optional.
* Device → host messages are optional except DEVICE_INFO. Unknown message types are
  ignored in both directions.

## 4. Messages

### 4.1 Host → device

| Type | Name | Payload |
|---|---|---|
| `0x01` | HELLO | `dgxi_hello_t` (32 B) |
| `0x02` | GOODBYE | none |
| `0x10` | METRICS | `dgxi_metrics_hdr_t` + sections (§5) |
| `0x20` | SET_CONFIG | `dgxi_config_t` (8 B) |

**`dgxi_hello_t`** (32 B)

| Off | Type | Field | Notes |
|---|---|---|---|
| 0 | u16 | `proto_version` | 1 |
| 2 | u16 | `interval_ms` | nominal METRICS period |
| 4 | u32 | `host_version` | `0x00MMmmpp` |
| 8 | char[24] | `hostname` | NUL-padded, may be empty (`send_hostname = false`) |

**`dgxi_config_t`** (8 B). `0xFF` in a u8 field means "keep the current value".

| Off | Type | Field | Notes |
|---|---|---|---|
| 0 | u8 | `brightness` | 0..254, 254 = the firmware's own safe maximum (the firmware still enforces its power cap) |
| 1 | u8 | `display_mode` | 0 auto, 1 bars, 2 text, 0xFF keep |
| 2 | u8 | `rotation` | 0 normal, 1 = 180°, 0xFF keep |
| 3 | u8 | reserved | 0 |
| 4 | u16 | `host_timeout_ms` | 0 = firmware default (§3) |
| 6 | u16 | reserved | 0 |

### 4.2 Device → host

| Type | Name | Payload |
|---|---|---|
| `0x81` | DEVICE_INFO | `dgxi_device_info_t` (52 B) |
| `0x82` | ACK | `dgxi_ack_t` (4 B), for SET_CONFIG |
| `0x83` | LOG | `u8 level` (0 debug … 3 error) + UTF-8 text, logged by the daemon |

**`dgxi_device_info_t`** (52 B)

| Off | Type | Field | Notes |
|---|---|---|---|
| 0 | u16 | `proto_version` | 1 |
| 2 | u8 | `board_type` | 1 lite-25, 2 matrix-80x8 |
| 3 | u8 | `hw_revision` | 1 |
| 4 | u16 | `width` | 25 / 80 |
| 6 | u16 | `height` | 1 / 8 |
| 8 | u32 | `fw_version` | `0x00MMmmpp` |
| 12 | u32 | `caps` | bit0 text, bit1 brightness, bit2 rotate, bit3 log |
| 16 | u16 | `max_payload` | 1024 |
| 18 | u16 | reserved | 0 |
| 20 | char[16] | `serial` | same as USB iSerialNumber |
| 36 | char[16] | `name` | for example `"DGXI Lite 25"` |

**`dgxi_ack_t`** (4 B): `u16 seq` (of the acked frame), `u8 type`, `u8 status`
(0 ok, 1 unsupported, 2 bad payload, 3 busy).

## 5. METRICS payload

```
payload = dgxi_metrics_hdr_t | section | section | ...
section = dgxi_section_hdr_t { u8 id, u8 index, u16 len } | body[len]
```

**`dgxi_metrics_hdr_t`** (8 B)

| Off | Type | Field | Notes |
|---|---|---|---|
| 0 | u32 | `host_uptime_ms` | monotonic since daemon start, wraps |
| 4 | u16 | `interval_ms` | expected time until the next METRICS |
| 6 | u8 | `section_count` | |
| 7 | u8 | `flags` | bit0 `FIRST_SAMPLE`: rates and utilisation are 0 because no delta exists yet |

Sections can arrive **in any order**. Iterate them with
`dgxi_metrics_begin()` / `dgxi_metrics_next()` and skip unknown `id`s.
What the host sends every time: CPU, MEMORY, CPU_CORES (if any CPUs), one DISK per
disk (0..8), one GPU per GPU (0..8). A machine without a GPU simply has no GPU
sections.

### Units and "n/a"

| Quantity | Encoding | n/a |
|---|---|---|
| Utilisation (`util`, `busy`, …) | u16, 0.01 % steps, 0..10000 | `0xFFFF` |
| Per-core utilisation | u8, 1 % steps, 0..100 | `0xFF` (CPU offline) |
| Temperature | i16, 0.1 °C | `-32768` (`0x8000`) |
| Power | u16, 0.1 W | `0xFFFF` |
| Memory | u32 MiB | |
| Disk space | u32 GiB | 0 if nothing mounted |
| Throughput | u32 KiB/s | |
| Strings | fixed char[N], NUL-padded, **not** NUL-terminated when full | |

### 5.1 `DGXI_SEC_CPU` = 0x01, `dgxi_cpu_t` (12 B), index 0

| Off | Type | Field | Notes |
|---|---|---|---|
| 0 | u16 | `util` | all logical CPUs; iowait counts as idle |
| 2 | u16 | `core_count` | logical CPUs = length of CPU_CORES |
| 4 | i16 | `temp_dc` | package / Tctl / thermal zone |
| 6 | u16 | `freq_mhz` | average current frequency, `0xFFFF` n/a |
| 8 | u16 | `load1_x100` | 1-minute load average × 100 |
| 10 | u16 | `iowait` | 0.01 % |

### 5.2 `DGXI_SEC_CPU_CORES` = 0x02, `u8[core_count]`, index 0

Percent per logical CPU in kernel order (cpu0, cpu1, …), at most 256 entries.
Offline CPUs are `0xFF`. The DGX Spark has 20 entries and the DGX Station 72;
workstations can have up to 256.

### 5.3 `DGXI_SEC_MEMORY` = 0x03, `dgxi_memory_t` (20 B), index 0

| Off | Type | Field | Notes |
|---|---|---|---|
| 0 | u32 | `total_mib` | |
| 4 | u32 | `used_mib` | total − MemAvailable (same as `free`) |
| 8 | u32 | `swap_total_mib` | |
| 12 | u32 | `swap_used_mib` | |
| 16 | u16 | `util` | used / total |
| 18 | u16 | `swap_util` | `0xFFFF` if no swap |

### 5.4 `DGXI_SEC_DISK` = 0x04, `dgxi_disk_t` (28 B), index 0..7

Physical, non-removable disks (or the configured list), sorted by name.

| Off | Type | Field | Notes |
|---|---|---|---|
| 0 | char[12] | `name` | `"nvme0n1"` |
| 12 | u16 | `busy` | share of time with I/O in flight ("SSD utilisation") |
| 14 | u16 | `space_util` | used / (used + available), summed over every filesystem on the disk, its partitions and the LVM/LUKS/RAID devices stacked on it. `0xFFFF` if none is mounted |
| 16 | u32 | `read_kibps` | |
| 20 | u32 | `write_kibps` | |
| 24 | u32 | `space_total_gib` | used + available |

### 5.5 `DGXI_SEC_GPU` = 0x05, `dgxi_gpu_t` (36 B), index 0..7

NVIDIA GPUs first (NVML order), then AMD GPUs.

| Off | Type | Field | Notes |
|---|---|---|---|
| 0 | u16 | `util` | SM / graphics engine busy |
| 2 | u16 | `mem_util` | mem_used / mem_total (capacity), `0xFFFF` if unknown |
| 4 | u32 | `mem_total_mib` | |
| 8 | u32 | `mem_used_mib` | |
| 12 | i16 | `temp_dc` | |
| 14 | u16 | `power_dw` | current draw |
| 16 | u16 | `power_limit_dw` | enforced limit |
| 18 | u8 | `flags` | bit0 `MEM_UNIFIED`, bit1 `MEM_VALID`, bit2 `TEMP_VALID`, bit3 `POWER_VALID` |
| 19 | u8 | `vendor` | 1 NVIDIA, 2 AMD |
| 20 | char[16] | `name` | shortened: `"GB10"`, `"RTX 4090"`, `"PRO W7900"` |

**Unified memory (DGX Spark GB10).** The GPU has no VRAM of its own, and NVML reports
its memory as "Not Supported". The host then sets `MEM_UNIFIED` and fills the `mem_*`
fields from **system** memory, so `mem_util` equals MEMORY `util`. For a lite layout
that draws a VRAM dot, the firmware can either draw it (it mirrors RAM) or leave it
out when `MEM_UNIFIED` is set.

## 6. Compatibility rules (forward and backward)

1. Structs only **grow by appending** fields. Copy sections with
   `dgxi_section_copy(&s, &dst, sizeof dst)`: it copies `min(len, sizeof)` bytes,
   fills the rest with `0xFF`, and ignores extra bytes. As a result, **any field
   added after v1 must use all-ones as its "n/a" value.**
2. Unknown section ids, unknown message types and reserved bits are ignored.
3. New section ids start at `0x06` (reserved for network, fans, …).
4. Anything that cannot follow rules 1–3 bumps `DGXI_PROTO_VERSION`. Receivers drop
   frames whose version they don't implement.

## 7. Firmware implementation guide

Files to vendor into the firmware: `dgxi_protocol.h`, `dgxi_codec.h`, `dgxi_codec.c`.

```c
#include "dgxi_codec.h"
#include "tusb.h"

static dgxi_decoder_t rx;           /* ~2.1 KB, static */
static uint16_t tx_seq;

static void send(uint8_t type, const void *p, uint16_t len) {
    static uint8_t out[DGXI_MAX_WIRE_FRAME];
    size_t n = dgxi_frame_encode(type, tx_seq++, p, len, out, sizeof out);
    tud_cdc_write(out, n);
    tud_cdc_write_flush();
}

void usb_rx_task(void) {             /* call from the main loop */
    uint8_t buf[64];
    while (tud_cdc_available()) {
        uint32_t n = tud_cdc_read(buf, sizeof buf);
        for (uint32_t i = 0; i < n; i++) {
            dgxi_frame_t f;
            if (dgxi_decoder_push(&rx, buf[i], &f) != DGXI_DEC_FRAME) continue;
            switch (f.type) {
            case DGXI_MSG_HELLO:      send(DGXI_MSG_DEVICE_INFO, &g_info, sizeof g_info); break;
            case DGXI_MSG_METRICS:    parse_metrics(&f); last_rx_ms = now_ms(); break; /* see tests/test_protocol.c */
            case DGXI_MSG_SET_CONFIG: apply_config(&f); { dgxi_ack_t a = {f.seq, f.type, DGXI_ACK_OK};
                                      send(DGXI_MSG_ACK, &a, sizeof a); } break;
            case DGXI_MSG_GOODBYE:    enter_idle(); break;
            default: break;
            }
        }
    }
}
```

* Initialise `rx` once with `dgxi_decoder_init(&rx)`. Parse METRICS into a
  `fw_metrics_t` the way `fw_parse_metrics()` in
  [`tests/test_protocol.c`](tests/test_protocol.c) does, then hand it to the renderer
  through a double buffer. A natural RP2350 split is USB + parsing on core 0 and
  rendering / PIO / DMA on core 1.
* The host updates at 2 Hz by default and the LEDs refresh at 60 Hz, so interpolate
  (for example an exponential moving average) between METRICS frames for smooth fills.
* Don't trust ranges: clamp `util > 10000`, and handle `core_count` greater than the
  pixel count and fields that are `n/a`.
* **Acceptance test:** decode every file in [`vectors/`](vectors/) and compare against
  [`vectors/README.md`](vectors/README.md). `tests/test_protocol.c` does exactly this
  and builds as plain C11.

## 8. Presentation guidance (non-normative)

The firmware owns presentation. These are starting points that the simulator
(`dgxi-sim`) also follows.

**Lite (25 × 1).** One segment per group, with one dark LED between segments:

| GPUs | Segments (LED counts) |
|---|---|
| 0 | CPU+RAM (25) |
| 1 (DGX Spark) | CPU+RAM (12) · GPU0+VRAM0 (12) |
| ≥2 | CPU+RAM (8) · GPU0+VRAM0 (8) · GPU1+VRAM1 (7) |

Within a segment, the fill shows `util`, in the segment's colour on a dim background,
and a single white dot sits at `round(mem_util × (w − 1))`. Respect the brightness cap.

**Matrix (80 × 8).** For example, left zone CPU: per-core bar graph from CPU_CORES
(downsample when `core_count` > the columns available), with RAM as a horizontal
line. Right zone GPU(s): util bar + VRAM bar + temperature text. With text enabled,
alternate pages: `CPU 37% 48°C`, `RAM 30/121G`, `GB10 90%`, `nvme0n1 12%`. Show the
HELLO hostname briefly on connect.

## 9. Test vectors

`vectors/*.bin` are complete wire frames, including the trailing `0x00`. Each has a
`.hex` dump next to it. The host unit tests regenerate them and fail if the encoder
ever changes the bytes. The decoded values are listed in
[`vectors/README.md`](vectors/README.md).

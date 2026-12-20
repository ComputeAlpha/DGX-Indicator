# Golden wire vectors (protocol v1)

Each `*.bin` file is **one complete wire frame**: COBS-encoded header, payload and
CRC, followed by the `0x00` delimiter. Next to it, `*.hex` is a readable dump.
The host unit test `golden_vectors` regenerates every frame from fixed inputs and
fails if the bytes change. `protocol/tests/test_protocol.c` decodes them in plain C,
the way the firmware will.

Regenerate only after an intentional protocol change:
`DGXI_REGEN_VECTORS=1 build/dgxi_unit_tests golden`

| File | Dir | Type | seq | Decoded content |
|---|---|---|---|---|
| `host_hello` | H→D | HELLO | 0 | proto 1, interval 500 ms, host 0.1.0, hostname `spark-a1b2` |
| `host_metrics_spark` | H→D | METRICS | 1 | DGX Spark-like machine, see below |
| `host_metrics_workstation` | H→D | METRICS | 2 | x86 workstation with 2 GPUs, see below |
| `host_set_config` | H→D | SET_CONFIG | 3 | brightness 128, mode auto (0), rotation 1 (180°), timeout 0 |
| `host_goodbye` | H→D | GOODBYE | 4 | empty payload |
| `dev_device_info_lite` | D→H | DEVICE_INFO | 0 | board 1, 25×1, fw 0.1.0, caps brightness+rotate, serial `E6614103E7452D2F`, name `DGXI Lite 25` |
| `dev_device_info_matrix` | D→H | DEVICE_INFO | 0 | board 2, 80×8, caps text+brightness+rotate, name `DGXI Matrix 80x8` (fills all 16 bytes, no NUL) |
| `dev_ack` | D→H | ACK | 1 | acks seq 3, type SET_CONFIG, status OK |
| `dev_log` | D→H | LOG | 2 | level 1 (info), text `boot ok` |

## `host_metrics_spark`: 5 sections, uptime 60000 ms, interval 500 ms, flags 0

* **CPU:** util 3750 (37.50 %), 20 cores, temp 485 (48.5 °C), 2808 MHz, load1 750, iowait 100
* **CPU_CORES:** 20 entries: 0, 5, 10, …, 95
* **MEMORY:** 123904 MiB total, 30720 used, util 2479; swap 16384/1024 MiB, swap_util 625
* **DISK[0]:** `nvme0n1`, busy 1250, space_util 2703, read 512 KiB/s, write 64 KiB/s, 3700 GiB
* **GPU[0]:** `GB10`, NVIDIA, util 9000, flags UNIFIED|MEM_VALID|TEMP_VALID|POWER_VALID (0x0F),
  memory mirrors system RAM (123904/30720 MiB, mem_util 2479), temp 550, power 423 (42.3 W),
  limit n/a (0xFFFF)

## `host_metrics_workstation`: 7 sections, uptime 4294967000 ms, interval 250 ms

* **CPU:** util 500, 16 cores, temp n/a (-32768), freq n/a (0xFFFF), load1 80
* **CPU_CORES:** 16 entries of 5, except cpu7 = 0xFF (offline)
* **MEMORY:** 65536/49152 MiB, util 7500, no swap (swap_util 0xFFFF)
* **DISK[0]:** `nvme0n1`, idle, space_util 1111, 1800 GiB; **DISK[1]:** `sda`, busy 10000, write
  307200 KiB/s, nothing mounted (space_util 0xFFFF, 0 GiB)
* **GPU[0]:** `RTX 4090`, util 10000, 20000/24564 MiB (mem_util 8142), temp 710, 412.5 W / 450 W,
  flags MEM_VALID|TEMP_VALID|POWER_VALID
* **GPU[1]:** `PRO W7900`, AMD, util 0, 0/49152 MiB, flags MEM_VALID only

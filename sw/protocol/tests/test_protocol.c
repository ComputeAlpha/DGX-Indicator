/*
 * Firmware-style acceptance test for the protocol codec, in plain C11.
 *
 * Decodes the golden wire vectors in protocol/vectors/ exactly the way the
 * device firmware should: byte-wise dgxi_decoder_push(), packed structs and
 * dgxi_section_copy(). Port this test (or link it) into the firmware's unit
 * tests; the expected values are documented in protocol/vectors/README.md.
 *
 *   usage: dgxi_protocol_c_test <vectors-dir>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <stddef.h>

#include "dgxi_codec.h"

/* Pin the byte offsets documented in PROTOCOL.md. */
#define AT(type, field, off) _Static_assert(offsetof(type, field) == (off), #type "." #field)
AT(dgxi_frame_hdr_t, seq, 4);           AT(dgxi_frame_hdr_t, len, 6);
AT(dgxi_hello_t, host_version, 4);      AT(dgxi_hello_t, hostname, 8);
AT(dgxi_device_info_t, width, 4);       AT(dgxi_device_info_t, fw_version, 8);
AT(dgxi_device_info_t, caps, 12);       AT(dgxi_device_info_t, max_payload, 16);
AT(dgxi_device_info_t, serial, 20);     AT(dgxi_device_info_t, name, 36);
AT(dgxi_config_t, host_timeout_ms, 4);
AT(dgxi_metrics_hdr_t, interval_ms, 4); AT(dgxi_metrics_hdr_t, section_count, 6);
AT(dgxi_cpu_t, temp_dc, 4);             AT(dgxi_cpu_t, iowait, 10);
AT(dgxi_memory_t, util, 16);            AT(dgxi_memory_t, swap_util, 18);
AT(dgxi_disk_t, busy, 12);              AT(dgxi_disk_t, read_kibps, 16);
AT(dgxi_disk_t, space_total_gib, 24);
AT(dgxi_gpu_t, mem_total_mib, 4);       AT(dgxi_gpu_t, temp_dc, 12);
AT(dgxi_gpu_t, power_limit_dw, 16);     AT(dgxi_gpu_t, flags, 18);
AT(dgxi_gpu_t, vendor, 19);             AT(dgxi_gpu_t, name, 20);
_Static_assert(DGXI_MAX_WIRE_FRAME == 1040, "wire frame size documented in PROTOCOL.md");

static int failures = 0;
#define EXPECT(c)                                                          \
    do {                                                                   \
        if (!(c)) {                                                        \
            fprintf(stderr, "  %s:%d: EXPECT(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static uint8_t file_buf[4096];

/* Reads <dir>/<name>.bin and decodes exactly one frame from it. */
static int load_frame(const char *dir, const char *name, dgxi_decoder_t *d, dgxi_frame_t *f) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s.bin", dir, name);
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        fprintf(stderr, "  cannot open %s\n", path);
        failures++;
        return 0;
    }
    size_t n = fread(file_buf, 1, sizeof file_buf, fp);
    fclose(fp);
    dgxi_decoder_init(d);
    int frames = 0;
    for (size_t i = 0; i < n; ++i) {
        dgxi_dec_result_t r = dgxi_decoder_push(d, file_buf[i], f);
        if (r == DGXI_DEC_FRAME) frames++;
        else if (r < 0) {
            fprintf(stderr, "  %s: decode error %d\n", name, (int)r);
            failures++;
        }
    }
    EXPECT(frames == 1);
    EXPECT(n > 0 && file_buf[n - 1] == 0x00);
    return frames == 1;
}

typedef struct {
    dgxi_metrics_hdr_t hdr;
    dgxi_cpu_t cpu;
    uint8_t cores[DGXI_MAX_CPU_CORES];
    uint16_t n_cores;
    dgxi_memory_t mem;
    dgxi_disk_t disk[DGXI_MAX_DISKS];
    uint8_t n_disks;
    dgxi_gpu_t gpu[DGXI_MAX_GPUS];
    uint8_t n_gpus;
} fw_metrics_t;

/* What the firmware's METRICS handler should look like. */
static int fw_parse_metrics(const dgxi_frame_t *f, fw_metrics_t *m) {
    memset(m, 0, sizeof *m);
    dgxi_section_iter_t it;
    if (!dgxi_metrics_begin(f->payload, f->len, &m->hdr, &it)) return 0;
    dgxi_section_t s;
    int r;
    while ((r = dgxi_metrics_next(&it, &s)) == 1) {
        switch (s.id) {
            case DGXI_SEC_CPU: dgxi_section_copy(&s, &m->cpu, sizeof m->cpu); break;
            case DGXI_SEC_CPU_CORES:
                m->n_cores = s.len > DGXI_MAX_CPU_CORES ? DGXI_MAX_CPU_CORES : s.len;
                memcpy(m->cores, s.body, m->n_cores);
                break;
            case DGXI_SEC_MEMORY: dgxi_section_copy(&s, &m->mem, sizeof m->mem); break;
            case DGXI_SEC_DISK:
                if (s.index < DGXI_MAX_DISKS) {
                    dgxi_section_copy(&s, &m->disk[s.index], sizeof(dgxi_disk_t));
                    if (s.index + 1 > m->n_disks) m->n_disks = (uint8_t)(s.index + 1);
                }
                break;
            case DGXI_SEC_GPU:
                if (s.index < DGXI_MAX_GPUS) {
                    dgxi_section_copy(&s, &m->gpu[s.index], sizeof(dgxi_gpu_t));
                    if (s.index + 1 > m->n_gpus) m->n_gpus = (uint8_t)(s.index + 1);
                }
                break;
            default: break; /* unknown section: skip (forward compatible) */
        }
    }
    return r == 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <vectors-dir>\n", argv[0]);
        return 2;
    }
    const char *dir = argv[1];
    static dgxi_decoder_t dec;
    dgxi_frame_t f;
    fw_metrics_t m;

    EXPECT(dgxi_crc16((const uint8_t *)"123456789", 9) == 0x29B1);

    if (load_frame(dir, "host_hello", &dec, &f)) {
        dgxi_hello_t h;
        EXPECT(f.type == DGXI_MSG_HELLO && f.seq == 0 && f.len == sizeof h);
        memcpy(&h, f.payload, sizeof h);
        EXPECT(h.proto_version == 1 && h.interval_ms == 500 && h.host_version == 0x000100);
        EXPECT(strncmp(h.hostname, "spark-a1b2", sizeof h.hostname) == 0);
    }

    if (load_frame(dir, "host_metrics_spark", &dec, &f)) {
        EXPECT(f.type == DGXI_MSG_METRICS && f.seq == 1);
        EXPECT(fw_parse_metrics(&f, &m));
        EXPECT(m.hdr.host_uptime_ms == 60000 && m.hdr.interval_ms == 500 && m.hdr.flags == 0);
        EXPECT(m.hdr.section_count == 5);
        EXPECT(m.cpu.util == 3750 && m.cpu.core_count == 20 && m.cpu.temp_dc == 485);
        EXPECT(m.cpu.freq_mhz == 2808 && m.cpu.load1_x100 == 750 && m.cpu.iowait == 100);
        EXPECT(m.n_cores == 20 && m.cores[0] == 0 && m.cores[19] == 95);
        EXPECT(m.mem.total_mib == 123904 && m.mem.used_mib == 30720);
        EXPECT(m.mem.util == 2479 && m.mem.swap_util == 625);
        EXPECT(m.n_disks == 1 && strncmp(m.disk[0].name, "nvme0n1", 12) == 0);
        EXPECT(m.disk[0].busy == 1250 && m.disk[0].read_kibps == 512 && m.disk[0].write_kibps == 64);
        EXPECT(m.disk[0].space_util == 2703 && m.disk[0].space_total_gib == 3700);
        EXPECT(m.n_gpus == 1);
        EXPECT(m.gpu[0].util == 9000 && m.gpu[0].mem_util == 2479);
        EXPECT(m.gpu[0].flags == (DGXI_GPUF_MEM_UNIFIED | DGXI_GPUF_MEM_VALID | DGXI_GPUF_TEMP_VALID |
                                  DGXI_GPUF_POWER_VALID));
        EXPECT(m.gpu[0].vendor == DGXI_GPU_VENDOR_NVIDIA && m.gpu[0].temp_dc == 550);
        EXPECT(m.gpu[0].power_dw == 423 && m.gpu[0].power_limit_dw == DGXI_NA_U16);
        EXPECT(strncmp(m.gpu[0].name, "GB10", 16) == 0);
    }

    if (load_frame(dir, "host_metrics_workstation", &dec, &f)) {
        EXPECT(f.type == DGXI_MSG_METRICS && f.seq == 2);
        EXPECT(fw_parse_metrics(&f, &m));
        EXPECT(m.hdr.host_uptime_ms == 4294967000u && m.hdr.interval_ms == 250);
        EXPECT(m.cpu.util == 500 && m.cpu.temp_dc == DGXI_NA_I16 && m.cpu.freq_mhz == DGXI_NA_U16);
        EXPECT(m.n_cores == 16 && m.cores[7] == DGXI_NA_U8 && m.cores[8] == 5);
        EXPECT(m.mem.util == 7500 && m.mem.swap_util == DGXI_NA_U16);
        EXPECT(m.n_disks == 2);
        EXPECT(m.disk[0].space_util == 1111 && m.disk[0].busy == 0);
        EXPECT(strncmp(m.disk[1].name, "sda", 12) == 0 && m.disk[1].busy == 10000);
        EXPECT(m.disk[1].space_util == DGXI_NA_U16 && m.disk[1].write_kibps == 307200);
        EXPECT(m.n_gpus == 2);
        EXPECT(m.gpu[0].util == 10000 && m.gpu[0].mem_total_mib == 24564 && m.gpu[0].mem_used_mib == 20000);
        EXPECT(m.gpu[0].mem_util == 8142 && m.gpu[0].power_dw == 4125 && m.gpu[0].power_limit_dw == 4500);
        EXPECT(strncmp(m.gpu[0].name, "RTX 4090", 16) == 0);
        EXPECT(m.gpu[1].vendor == DGXI_GPU_VENDOR_AMD && m.gpu[1].util == 0 && m.gpu[1].mem_util == 0);
        EXPECT(m.gpu[1].flags == DGXI_GPUF_MEM_VALID); /* no temp/power, discrete memory */
        EXPECT(m.gpu[1].temp_dc == DGXI_NA_I16 && m.gpu[1].power_dw == DGXI_NA_U16);
        EXPECT(strncmp(m.gpu[1].name, "PRO W7900", 16) == 0);
    }

    if (load_frame(dir, "host_set_config", &dec, &f)) {
        dgxi_config_t c;
        EXPECT(f.type == DGXI_MSG_SET_CONFIG && f.seq == 3 && f.len == sizeof c);
        memcpy(&c, f.payload, sizeof c);
        EXPECT(c.brightness == 128 && c.display_mode == DGXI_MODE_AUTO && c.rotation == 1 && c.host_timeout_ms == 0);
    }

    if (load_frame(dir, "host_goodbye", &dec, &f)) EXPECT(f.type == DGXI_MSG_GOODBYE && f.seq == 4 && f.len == 0);

    if (load_frame(dir, "dev_device_info_lite", &dec, &f)) {
        dgxi_device_info_t di;
        EXPECT(f.type == DGXI_MSG_DEVICE_INFO && f.len == sizeof di);
        memcpy(&di, f.payload, sizeof di);
        EXPECT(di.board_type == DGXI_BOARD_LITE_25 && di.width == 25 && di.height == 1);
        EXPECT(di.max_payload == DGXI_MAX_PAYLOAD && memcmp(di.serial, "E6614103E7452D2F", 16) == 0);
    }
    if (load_frame(dir, "dev_device_info_matrix", &dec, &f)) {
        dgxi_device_info_t di;
        memcpy(&di, f.payload, sizeof di);
        EXPECT(di.board_type == DGXI_BOARD_MATRIX_80X8 && di.width == 80 && di.height == 8);
        EXPECT(di.caps & DGXI_DEVCAP_TEXT);
    }
    if (load_frame(dir, "dev_ack", &dec, &f)) {
        EXPECT(f.type == DGXI_MSG_ACK && f.len == 4 && dgxi_rd_u16(f.payload) == 3);
        EXPECT(f.payload[2] == DGXI_MSG_SET_CONFIG && f.payload[3] == DGXI_ACK_OK);
    }
    if (load_frame(dir, "dev_log", &dec, &f)) {
        EXPECT(f.type == DGXI_MSG_LOG && f.len == 8 && f.payload[0] == 1 && memcmp(f.payload + 1, "boot ok", 7) == 0);
    }

    printf("protocol C test: %s (%d failure%s)\n", failures ? "FAIL" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}

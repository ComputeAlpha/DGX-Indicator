/*
 * DGX-Indicator wire protocol, version 1.
 *
 * SINGLE SOURCE OF TRUTH shared by the host daemon (C++) and the device
 * firmware (RP2354A / RP2350B, Pico SDK, C). Pure C99 + GCC/Clang packed
 * attribute, no dependencies. See PROTOCOL.md for the full specification.
 *
 * Conventions (all multi-byte fields are LITTLE-ENDIAN, structs are packed):
 *   - Utilisation  : uint16, units of 0.01 %   (0..10000), DGXI_NA_U16 = n/a
 *   - Per-core util: uint8,  units of 1 %      (0..100),   DGXI_NA_U8  = n/a
 *   - Temperature  : int16,  units of 0.1 degC,            DGXI_NA_I16 = n/a
 *   - Power        : uint16, units of 0.1 W,               DGXI_NA_U16 = n/a
 *   - Memory/space : uint32, MiB (memory) / GiB (disk space)
 *   - Throughput   : uint32, KiB/s
 *   - Strings      : fixed-size char arrays, UTF-8, NUL-padded, NOT
 *                    guaranteed to be NUL-terminated when full.
 *
 * Compatibility rules:
 *   - Every struct below may only GROW by appending fields (append-only).
 *     Readers copy min(len, sizeof(struct)) bytes, fill missing trailing
 *     bytes with 0xFF (dgxi_section_copy) and ignore extra trailing bytes.
 *     Therefore every field appended after v1 MUST use all-ones as its "n/a"
 *     value. (v1 fields are always sent in full by a v1 host.)
 *   - Unknown message types and unknown metric sections MUST be ignored.
 *   - A change that breaks the above bumps DGXI_PROTO_VERSION.
 */
#ifndef DGXI_PROTOCOL_H
#define DGXI_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DGXI_PACKED __attribute__((packed))

#ifdef __cplusplus
#define DGXI_STATIC_ASSERT(c, m) static_assert(c, m)
#else
#define DGXI_STATIC_ASSERT(c, m) _Static_assert(c, m)
#endif

/* ------------------------------------------------------------------------ */
/* Versions, limits, sentinels                                              */
/* ------------------------------------------------------------------------ */

#define DGXI_PROTO_VERSION 1u

/* Largest payload either side will ever send. Receivers drop bigger frames. */
#define DGXI_MAX_PAYLOAD 1024u
/* header(8) + payload + crc(2) */
#define DGXI_MAX_RAW_FRAME (8u + DGXI_MAX_PAYLOAD + 2u)
/* COBS worst case: +1 byte per 254, +1 leading code byte. */
#define DGXI_MAX_COBS_FRAME (DGXI_MAX_RAW_FRAME + (DGXI_MAX_RAW_FRAME / 254u) + 1u)
/* COBS frame + 0x00 delimiter */
#define DGXI_MAX_WIRE_FRAME (DGXI_MAX_COBS_FRAME + 1u)

#define DGXI_NA_U8 0xFFu
#define DGXI_NA_U16 0xFFFFu
#define DGXI_NA_U32 0xFFFFFFFFu
#define DGXI_NA_I16 ((int16_t)-32768)

#define DGXI_UTIL_SCALE 10000u /* 100.00 % */

/* Array caps the host enforces (so device buffers can be sized statically) */
#define DGXI_MAX_CPU_CORES 256u
#define DGXI_MAX_DISKS 8u
#define DGXI_MAX_GPUS 8u

/* Device considers the host gone if no METRICS for
 * max(DGXI_HOST_TIMEOUT_FACTOR * interval_ms, DGXI_HOST_TIMEOUT_MIN_MS). */
#define DGXI_HOST_TIMEOUT_FACTOR 4u
#define DGXI_HOST_TIMEOUT_MIN_MS 2000u

/* USB identity the host matches on (substring of iProduct, case-sensitive). */
#define DGXI_USB_PRODUCT_MATCH "DGX Indicator"

/* ------------------------------------------------------------------------ */
/* Framing                                                                  */
/*                                                                          */
/* wire  = COBS( header | payload[len] | crc16_le ) | 0x00                  */
/* crc16 = CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no reflection,     */
/*         xorout 0) over header + payload.                                 */
/* ------------------------------------------------------------------------ */

typedef struct DGXI_PACKED {
    uint8_t version;  /* DGXI_PROTO_VERSION */
    uint8_t type;     /* dgxi_msg_type_t */
    uint8_t flags;    /* reserved, send 0 */
    uint8_t reserved; /* send 0 */
    uint16_t seq;     /* per-link sender sequence number, wraps */
    uint16_t len;     /* payload length in bytes, <= DGXI_MAX_PAYLOAD */
} dgxi_frame_hdr_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_frame_hdr_t) == 8, "frame header size");

typedef enum {
    /* host -> device */
    DGXI_MSG_HELLO = 0x01,      /* payload dgxi_hello_t; device answers DEVICE_INFO */
    DGXI_MSG_GOODBYE = 0x02,    /* no payload; host is stopping -> device idles   */
    DGXI_MSG_METRICS = 0x10,    /* payload dgxi_metrics_hdr_t + sections          */
    DGXI_MSG_SET_CONFIG = 0x20, /* payload dgxi_config_t; device answers ACK      */

    /* device -> host */
    DGXI_MSG_DEVICE_INFO = 0x81, /* payload dgxi_device_info_t                    */
    DGXI_MSG_ACK = 0x82,         /* payload dgxi_ack_t                            */
    DGXI_MSG_LOG = 0x83          /* payload dgxi_log_t (+ text)                   */
} dgxi_msg_type_t;

/* ------------------------------------------------------------------------ */
/* HELLO (host -> device)                                                   */
/* ------------------------------------------------------------------------ */

typedef struct DGXI_PACKED {
    uint16_t proto_version; /* DGXI_PROTO_VERSION */
    uint16_t interval_ms;   /* nominal METRICS period */
    uint32_t host_version;  /* daemon version, 0x00MMmmpp */
    char hostname[24];      /* may be all-NUL if disabled in host config */
} dgxi_hello_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_hello_t) == 32, "hello size");

/* ------------------------------------------------------------------------ */
/* DEVICE_INFO (device -> host), answer to HELLO                            */
/* ------------------------------------------------------------------------ */

typedef enum {
    DGXI_BOARD_UNKNOWN = 0,
    DGXI_BOARD_LITE_25 = 1,   /* indicator_lite_v1_25LX: 25 x 1, RP2354A */
    DGXI_BOARD_MATRIX_80X8 = 2 /* indicator_v1_640LX:     80 x 8, RP2354B */
} dgxi_board_type_t;

/* Device capability bits (dgxi_device_info_t.caps) */
#define DGXI_DEVCAP_TEXT (1u << 0)       /* can render text */
#define DGXI_DEVCAP_BRIGHTNESS (1u << 1) /* honours dgxi_config_t.brightness */
#define DGXI_DEVCAP_ROTATE (1u << 2)     /* honours dgxi_config_t.rotation */
#define DGXI_DEVCAP_LOG (1u << 3)        /* may emit LOG messages */

typedef struct DGXI_PACKED {
    uint16_t proto_version; /* DGXI_PROTO_VERSION implemented by firmware */
    uint8_t board_type;     /* dgxi_board_type_t */
    uint8_t hw_revision;    /* PCB revision, 1 = v1 */
    uint16_t width;         /* pixels: 25 (lite) / 80 (matrix) */
    uint16_t height;        /* pixels: 1 (lite)  / 8  (matrix) */
    uint32_t fw_version;    /* 0x00MMmmpp */
    uint32_t caps;          /* DGXI_DEVCAP_* */
    uint16_t max_payload;   /* largest payload the device accepts */
    uint16_t reserved;
    char serial[16];        /* unique id (e.g. RP2350 chip id, hex) */
    char name[16];          /* human-readable board name */
} dgxi_device_info_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_device_info_t) == 52, "device info size");

/* ------------------------------------------------------------------------ */
/* SET_CONFIG (host -> device). 0xFF in any u8 field = "keep current".       */
/* ------------------------------------------------------------------------ */

typedef enum {
    DGXI_MODE_AUTO = 0, /* firmware picks the best layout for the board */
    DGXI_MODE_BARS = 1, /* bars / fills only */
    DGXI_MODE_TEXT = 2, /* text + numbers (matrix board) */
    DGXI_MODE_KEEP = 0xFF
} dgxi_display_mode_t;

typedef struct DGXI_PACKED {
    uint8_t brightness;       /* 0..254, 254 = the firmware's own safe maximum */
    uint8_t display_mode;     /* dgxi_display_mode_t */
    uint8_t rotation;         /* 0 = normal, 1 = rotated 180 deg */
    uint8_t reserved0;
    uint16_t host_timeout_ms; /* 0 = firmware default (see DGXI_HOST_TIMEOUT_*) */
    uint16_t reserved1;
} dgxi_config_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_config_t) == 8, "config size");

/* ------------------------------------------------------------------------ */
/* ACK / LOG (device -> host)                                               */
/* ------------------------------------------------------------------------ */

typedef enum {
    DGXI_ACK_OK = 0,
    DGXI_ACK_UNSUPPORTED = 1, /* unknown or unhandled message type */
    DGXI_ACK_BAD_PAYLOAD = 2, /* payload too short / invalid values */
    DGXI_ACK_BUSY = 3
} dgxi_ack_status_t;

typedef struct DGXI_PACKED {
    uint16_t seq;  /* seq of the acknowledged frame */
    uint8_t type;  /* type of the acknowledged frame */
    uint8_t status; /* dgxi_ack_status_t */
} dgxi_ack_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_ack_t) == 4, "ack size");

typedef struct DGXI_PACKED {
    uint8_t level; /* 0 debug, 1 info, 2 warn, 3 error */
    /* followed by (len - 1) bytes of UTF-8 text, not NUL-terminated */
} dgxi_log_t;

/* ------------------------------------------------------------------------ */
/* METRICS (host -> device)                                                 */
/*                                                                          */
/* payload = dgxi_metrics_hdr_t | section* (section_count of them)          */
/* section = dgxi_section_hdr_t | body[len]                                 */
/* Sections may appear in any order. Multi-instance sections (DISK, GPU)    */
/* use `index` 0..n-1. Unknown section ids MUST be skipped using `len`.     */
/* ------------------------------------------------------------------------ */

/* dgxi_metrics_hdr_t.flags */
#define DGXI_MFLAG_FIRST_SAMPLE (1u << 0) /* rates/utils not yet meaningful (0) */

typedef struct DGXI_PACKED {
    uint32_t host_uptime_ms; /* monotonic ms since daemon start, wraps */
    uint16_t interval_ms;    /* nominal period until the next METRICS */
    uint8_t section_count;
    uint8_t flags;           /* DGXI_MFLAG_* */
} dgxi_metrics_hdr_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_metrics_hdr_t) == 8, "metrics header size");

typedef enum {
    DGXI_SEC_CPU = 0x01,       /* dgxi_cpu_t, index 0                            */
    DGXI_SEC_CPU_CORES = 0x02, /* uint8_t util_pct[len], index 0, logical cpu order */
    DGXI_SEC_MEMORY = 0x03,    /* dgxi_memory_t, index 0                         */
    DGXI_SEC_DISK = 0x04,      /* dgxi_disk_t, index 0..DGXI_MAX_DISKS-1         */
    DGXI_SEC_GPU = 0x05        /* dgxi_gpu_t,  index 0..DGXI_MAX_GPUS-1          */
    /* 0x06.. reserved for future use (network, fans, ...) */
} dgxi_section_id_t;

typedef struct DGXI_PACKED {
    uint8_t id;    /* dgxi_section_id_t */
    uint8_t index; /* instance number for multi-instance sections */
    uint16_t len;  /* body length in bytes */
} dgxi_section_hdr_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_section_hdr_t) == 4, "section header size");

typedef struct DGXI_PACKED {
    uint16_t util;        /* 0.01 %, all logical CPUs */
    uint16_t core_count;  /* logical CPUs (also length of CPU_CORES) */
    int16_t temp_dc;      /* 0.1 degC package/Tctl, DGXI_NA_I16 if unknown */
    uint16_t freq_mhz;    /* average current frequency, DGXI_NA_U16 if unknown */
    uint16_t load1_x100;  /* 1-minute load average * 100, saturates at 65534 */
    uint16_t iowait;      /* 0.01 %, time spent waiting for I/O */
} dgxi_cpu_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_cpu_t) == 12, "cpu size");

typedef struct DGXI_PACKED {
    uint32_t total_mib;
    uint32_t used_mib;      /* total - MemAvailable */
    uint32_t swap_total_mib;
    uint32_t swap_used_mib;
    uint16_t util;          /* 0.01 %, used/total */
    uint16_t swap_util;     /* 0.01 %, DGXI_NA_U16 if no swap */
} dgxi_memory_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_memory_t) == 20, "memory size");

typedef struct DGXI_PACKED {
    char name[12];          /* kernel name, e.g. "nvme0n1" */
    uint16_t busy;          /* 0.01 %, fraction of time with I/O in flight */
    uint16_t space_util;    /* 0.01 %, mounted filesystems on this disk, n/a if none */
    uint32_t read_kibps;
    uint32_t write_kibps;
    uint32_t space_total_gib; /* of mounted filesystems, 0 if none */
} dgxi_disk_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_disk_t) == 28, "disk size");

/* dgxi_gpu_t.flags */
#define DGXI_GPUF_MEM_UNIFIED (1u << 0) /* GPU shares system RAM (DGX Spark GB10):
                                           mem_* mirror system memory */
#define DGXI_GPUF_MEM_VALID (1u << 1)   /* mem_* fields are meaningful */
#define DGXI_GPUF_TEMP_VALID (1u << 2)
#define DGXI_GPUF_POWER_VALID (1u << 3)

typedef enum {
    DGXI_GPU_VENDOR_UNKNOWN = 0,
    DGXI_GPU_VENDOR_NVIDIA = 1,
    DGXI_GPU_VENDOR_AMD = 2
} dgxi_gpu_vendor_t;

typedef struct DGXI_PACKED {
    uint16_t util;           /* 0.01 %, SM / graphics engine busy */
    uint16_t mem_util;       /* 0.01 %, mem_used / mem_total (capacity) */
    uint32_t mem_total_mib;
    uint32_t mem_used_mib;
    int16_t temp_dc;         /* 0.1 degC */
    uint16_t power_dw;       /* 0.1 W, current draw */
    uint16_t power_limit_dw; /* 0.1 W, enforced limit */
    uint8_t flags;           /* DGXI_GPUF_* */
    uint8_t vendor;          /* dgxi_gpu_vendor_t */
    char name[16];           /* short model name, e.g. "NVIDIA GB10" */
} dgxi_gpu_t;
DGXI_STATIC_ASSERT(sizeof(dgxi_gpu_t) == 36, "gpu size");

#ifdef __cplusplus
}
#endif

#endif /* DGXI_PROTOCOL_H */

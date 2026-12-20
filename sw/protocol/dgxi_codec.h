/*
 * DGX-Indicator protocol codec: CRC-16, COBS, frame encode, streaming frame
 * decoder and METRICS section iterator.
 *
 * Portable C99, no malloc, no libc beyond <string.h>. Built into the host
 * daemon and intended to be dropped unchanged into the firmware.
 */
#ifndef DGXI_CODEC_H
#define DGXI_CODEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dgxi_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/* CRC-16/CCITT-FALSE. check("123456789") == 0x29B1 */
uint16_t dgxi_crc16_update(uint16_t crc, const uint8_t *data, size_t len);
static inline uint16_t dgxi_crc16(const uint8_t *data, size_t len) {
    return dgxi_crc16_update(0xFFFFu, data, len);
}

/* COBS encode. Output has no 0x00 bytes and no delimiter.
 * Returns encoded length, or 0 if out_cap is too small. */
size_t dgxi_cobs_encode(const uint8_t *in, size_t len, uint8_t *out, size_t out_cap);

/* COBS decode (input without delimiter). Returns decoded length, or -1 on
 * malformed input / overflow. */
int dgxi_cobs_decode(const uint8_t *in, size_t len, uint8_t *out, size_t out_cap);

/* Build a complete wire frame (COBS + trailing 0x00) into out.
 * Returns bytes written, or 0 if len > DGXI_MAX_PAYLOAD or out_cap too small.
 * Size out with DGXI_MAX_WIRE_FRAME to be always safe. */
size_t dgxi_frame_encode(uint8_t type, uint16_t seq, const uint8_t *payload, uint16_t len,
                         uint8_t *out, size_t out_cap);

/* A decoded frame. `payload` points into decoder-owned memory and stays valid
 * until the next dgxi_decoder_push() call. */
typedef struct {
    uint8_t version;
    uint8_t type;
    uint8_t flags;
    uint16_t seq;
    uint16_t len;
    const uint8_t *payload;
} dgxi_frame_t;

typedef enum {
    DGXI_DEC_NONE = 0,       /* need more bytes */
    DGXI_DEC_FRAME = 1,      /* *out holds a valid frame */
    DGXI_DEC_ERR_COBS = -1,  /* malformed COBS, frame dropped */
    DGXI_DEC_ERR_SHORT = -2, /* shorter than header + crc */
    DGXI_DEC_ERR_LEN = -3,   /* header len disagrees with frame size */
    DGXI_DEC_ERR_CRC = -4,
    DGXI_DEC_ERR_VERSION = -5,  /* frame version != DGXI_PROTO_VERSION */
    DGXI_DEC_ERR_OVERFLOW = -6  /* too many bytes before delimiter */
} dgxi_dec_result_t;

typedef struct {
    uint8_t enc[DGXI_MAX_COBS_FRAME];
    uint8_t raw[DGXI_MAX_RAW_FRAME];
    size_t n;
    bool overflow;
    /* statistics, never reset by the decoder itself */
    uint32_t frames_ok;
    uint32_t frames_bad;
} dgxi_decoder_t;

void dgxi_decoder_init(dgxi_decoder_t *d);

/* Feed one received byte. Bytes are buffered until a 0x00 delimiter. Empty
 * frames (consecutive 0x00) are silently skipped, which lets a sender emit a
 * leading 0x00 to flush a half-received frame on the other side. */
dgxi_dec_result_t dgxi_decoder_push(dgxi_decoder_t *d, uint8_t byte, dgxi_frame_t *out);

/* METRICS payload parsing */
typedef struct {
    uint8_t id;
    uint8_t index;
    uint16_t len;
    const uint8_t *body;
} dgxi_section_t;

typedef struct {
    const uint8_t *p;
    size_t remaining;
    uint8_t left; /* sections still announced by the header */
} dgxi_section_iter_t;

/* Returns false if the payload is too short for the header. */
bool dgxi_metrics_begin(const uint8_t *payload, size_t len, dgxi_metrics_hdr_t *hdr,
                        dgxi_section_iter_t *it);

/* Returns 1 with *out filled, 0 at the end, -1 if the payload is truncated. */
int dgxi_metrics_next(dgxi_section_iter_t *it, dgxi_section_t *out);

/* Copy a (possibly shorter or longer) section body into a fixed struct:
 * copies min(len, size) bytes and fills the rest with 0xFF ("n/a" for most
 * fields). Implements the append-only compatibility rule. */
void dgxi_section_copy(const dgxi_section_t *s, void *dst, size_t size);

/* Little-endian helpers (for firmware that prefers not to use packed structs) */
static inline uint16_t dgxi_rd_u16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static inline uint32_t dgxi_rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
static inline void dgxi_wr_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static inline void dgxi_wr_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

#ifdef __cplusplus
}
#endif

#endif /* DGXI_CODEC_H */

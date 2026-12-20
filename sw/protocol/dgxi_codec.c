#include "dgxi_codec.h"

#include <string.h>

uint16_t dgxi_crc16_update(uint16_t crc, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

size_t dgxi_cobs_encode(const uint8_t *in, size_t len, uint8_t *out, size_t out_cap) {
    /* worst case: one code byte per 254 data bytes, plus the leading one */
    if (out_cap < len + len / 254u + 1u) return 0;
    size_t code_pos = 0, o = 1;
    uint8_t code = 1;
    for (size_t i = 0; i < len; ++i) {
        if (in[i] == 0) {
            out[code_pos] = code;
            code = 1;
            code_pos = o++;
        } else {
            out[o++] = in[i];
            if (++code == 0xFF) {
                out[code_pos] = code;
                code = 1;
                /* canonical COBS: no new block if the input ends here */
                if (i + 1 == len) return o;
                code_pos = o++;
            }
        }
    }
    out[code_pos] = code;
    return o;
}

int dgxi_cobs_decode(const uint8_t *in, size_t len, uint8_t *out, size_t out_cap) {
    size_t i = 0, o = 0;
    while (i < len) {
        uint8_t code = in[i++];
        if (code == 0) return -1;
        for (uint8_t k = 1; k < code; ++k) {
            if (i >= len || in[i] == 0 || o >= out_cap) return -1;
            out[o++] = in[i++];
        }
        if (code != 0xFF && i < len) {
            if (o >= out_cap) return -1;
            out[o++] = 0;
        }
    }
    return (int)o;
}

size_t dgxi_frame_encode(uint8_t type, uint16_t seq, const uint8_t *payload, uint16_t len,
                         uint8_t *out, size_t out_cap) {
    if (len > DGXI_MAX_PAYLOAD) return 0;
    uint8_t raw[DGXI_MAX_RAW_FRAME];
    raw[0] = DGXI_PROTO_VERSION;
    raw[1] = type;
    raw[2] = 0;
    raw[3] = 0;
    dgxi_wr_u16(&raw[4], seq);
    dgxi_wr_u16(&raw[6], len);
    if (len) memcpy(&raw[8], payload, len);
    size_t n = 8u + len;
    dgxi_wr_u16(&raw[n], dgxi_crc16(raw, n));
    n += 2;
    if (out_cap < 2) return 0;
    size_t enc = dgxi_cobs_encode(raw, n, out, out_cap - 1);
    if (enc == 0) return 0;
    out[enc] = 0x00;
    return enc + 1;
}

void dgxi_decoder_init(dgxi_decoder_t *d) {
    memset(d, 0, sizeof(*d));
}

static dgxi_dec_result_t finish(dgxi_decoder_t *d, dgxi_frame_t *out) {
    int n = dgxi_cobs_decode(d->enc, d->n, d->raw, sizeof(d->raw));
    if (n < 0) return DGXI_DEC_ERR_COBS;
    if (n < 10) return DGXI_DEC_ERR_SHORT;
    uint16_t len = dgxi_rd_u16(&d->raw[6]);
    if ((size_t)len + 10u != (size_t)n) return DGXI_DEC_ERR_LEN;
    uint16_t crc = dgxi_rd_u16(&d->raw[8u + len]);
    if (crc != dgxi_crc16(d->raw, 8u + len)) return DGXI_DEC_ERR_CRC;
    if (d->raw[0] != DGXI_PROTO_VERSION) return DGXI_DEC_ERR_VERSION;
    out->version = d->raw[0];
    out->type = d->raw[1];
    out->flags = d->raw[2];
    out->seq = dgxi_rd_u16(&d->raw[4]);
    out->len = len;
    out->payload = &d->raw[8];
    return DGXI_DEC_FRAME;
}

dgxi_dec_result_t dgxi_decoder_push(dgxi_decoder_t *d, uint8_t byte, dgxi_frame_t *out) {
    if (byte != 0x00) {
        if (d->n < sizeof(d->enc)) {
            d->enc[d->n++] = byte;
        } else {
            d->overflow = true;
        }
        return DGXI_DEC_NONE;
    }
    /* delimiter */
    dgxi_dec_result_t r;
    if (d->overflow) {
        r = DGXI_DEC_ERR_OVERFLOW;
    } else if (d->n == 0) {
        return DGXI_DEC_NONE; /* empty frame: resync filler */
    } else {
        r = finish(d, out);
    }
    d->n = 0;
    d->overflow = false;
    if (r == DGXI_DEC_FRAME) {
        d->frames_ok++;
    } else {
        d->frames_bad++;
    }
    return r;
}

bool dgxi_metrics_begin(const uint8_t *payload, size_t len, dgxi_metrics_hdr_t *hdr,
                        dgxi_section_iter_t *it) {
    if (len < sizeof(dgxi_metrics_hdr_t)) return false;
    hdr->host_uptime_ms = dgxi_rd_u32(&payload[0]);
    hdr->interval_ms = dgxi_rd_u16(&payload[4]);
    hdr->section_count = payload[6];
    hdr->flags = payload[7];
    it->p = payload + sizeof(dgxi_metrics_hdr_t);
    it->remaining = len - sizeof(dgxi_metrics_hdr_t);
    it->left = hdr->section_count;
    return true;
}

int dgxi_metrics_next(dgxi_section_iter_t *it, dgxi_section_t *out) {
    if (it->left == 0) return 0;
    if (it->remaining < sizeof(dgxi_section_hdr_t)) return -1;
    uint16_t len = dgxi_rd_u16(&it->p[2]);
    if (it->remaining - sizeof(dgxi_section_hdr_t) < len) return -1;
    out->id = it->p[0];
    out->index = it->p[1];
    out->len = len;
    out->body = it->p + sizeof(dgxi_section_hdr_t);
    it->p += sizeof(dgxi_section_hdr_t) + len;
    it->remaining -= sizeof(dgxi_section_hdr_t) + len;
    it->left--;
    return 1;
}

void dgxi_section_copy(const dgxi_section_t *s, void *dst, size_t size) {
    size_t n = s->len < size ? s->len : size;
    memcpy(dst, s->body, n);
    if (n < size) memset((uint8_t *)dst + n, 0xFF, size - n);
}

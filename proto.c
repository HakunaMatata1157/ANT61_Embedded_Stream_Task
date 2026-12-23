/**
 * @file    proto.c
 * @brief   Frame encoder / decoder and CRC-16 (see proto.h).
 */
#include "proto.h"

#include <string.h>

uint16_t proto_crc16(uint16_t crc, const uint8_t *data, size_t len)
{
    /* Bit-wise implementation: no 512-byte lookup table (a quarter of the
     * Uno's RAM if it were not in flash). At 9600 baud a byte arrives
     * every ~1 ms, far longer than 8 shift steps take. */
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

size_t proto_encode(uint8_t type, uint8_t seq,
                    const uint8_t *payload, size_t len,
                    uint8_t *out, size_t out_size)
{
    if (len > PROTO_MAX_PAYLOAD || out == NULL ||
        out_size < len + PROTO_OVERHEAD || (len > 0 && payload == NULL)) {
        return 0;
    }
    out[0] = PROTO_SOF;
    out[1] = type;
    out[2] = seq;
    out[3] = (uint8_t)len;
    if (len > 0) {
        memcpy(&out[PROTO_HEADER_LEN], payload, len);
    }
    uint16_t crc = proto_crc16(PROTO_CRC16_INIT, &out[1], 3u + len);
    out[PROTO_HEADER_LEN + len]      = (uint8_t)(crc >> 8);
    out[PROTO_HEADER_LEN + len + 1u] = (uint8_t)(crc & 0xFFu);
    return len + PROTO_OVERHEAD;
}

void proto_decoder_init(proto_decoder_t *d, proto_frame_cb on_frame,
                        proto_error_cb on_error, void *ctx)
{
    memset(d, 0, sizeof(*d));
    d->on_frame = on_frame;
    d->on_error = on_error;
    d->ctx      = ctx;
}

int proto_decoder_reset(proto_decoder_t *d)
{
    int was_busy = (d->raw_len > 0);
    d->raw_len  = 0;
    d->expected = 0;
    return was_busy;
}

int proto_decoder_busy(const proto_decoder_t *d)
{
    return d->raw_len > 0;
}

/*
 * Feeding works on a small "work list" of bytes. Normally that list is
 * just the one new byte. When a frame is rejected, every byte of it after
 * its SOF is put back at the front of the work list, starting from the
 * next SOF, so a real frame hidden inside the bad one is still found.
 *
 * Bound: bytes held in raw[] plus bytes left in work[] never exceed
 * PROTO_MAX_FRAME (each byte is either in raw, in work, or dropped), so
 * the fixed-size arrays below cannot overflow.
 */
void proto_decoder_feed(proto_decoder_t *d, uint8_t byte)
{
    uint8_t work[PROTO_MAX_FRAME];
    size_t  n = 0, i = 0;

    work[n++] = byte;

    while (i < n) {
        uint8_t b = work[i++];
        proto_err_t err = PROTO_ERR_NONE;

        if (d->raw_len == 0) {
            if (b == PROTO_SOF) {           /* hunting for start of frame */
                d->raw[0]  = b;
                d->raw_len = 1;
            }
            continue;                       /* noise between frames: drop */
        }

        d->raw[d->raw_len++] = b;

        if (d->raw_len == PROTO_HEADER_LEN) {
            if (b > PROTO_MAX_PAYLOAD) {
                err = PROTO_ERR_LEN;
            } else {
                d->expected = (size_t)b + PROTO_OVERHEAD;
            }
        } else if (d->raw_len > PROTO_HEADER_LEN && d->raw_len == d->expected) {
            size_t   len  = d->raw[3];
            uint16_t calc = proto_crc16(PROTO_CRC16_INIT, &d->raw[1], 3u + len);
            /* Cast BEFORE shifting: on AVR 'int' is 16 bits, so a uint8_t
             * promoted to int and shifted by 8 can overflow signed int. */
            uint16_t recv = (uint16_t)(((uint16_t)d->raw[PROTO_HEADER_LEN + len] << 8) |
                                        (uint16_t)d->raw[PROTO_HEADER_LEN + len + 1u]);
            if (calc == recv) {
                d->frame.type = d->raw[1];
                d->frame.seq  = d->raw[2];
                d->frame.len  = (uint8_t)len;
                d->frame.crc  = recv;
                d->frame.payload = &d->raw[PROTO_HEADER_LEN];  /* no copy */
                d->raw_len  = 0;
                d->expected = 0;
                if (d->on_frame) { d->on_frame(d->ctx, &d->frame); }
                continue;
            }
            err = PROTO_ERR_CRC;
        }

        if (err != PROTO_ERR_NONE) {
            if (d->on_error) { d->on_error(d->ctx, err); }

            /* Re-scan: tail of the rejected frame (from its next SOF)
             * followed by whatever was still waiting in work[]. Done in
             * place (no second buffer): move the waiting bytes up, then
             * put the tail in front of them. */
            size_t k = 1;
            while (k < d->raw_len && d->raw[k] != PROTO_SOF) { k++; }
            size_t tail = d->raw_len - k;
            size_t rest = n - i;
            memmove(&work[tail], &work[i], rest);
            memcpy(work, &d->raw[k], tail);
            n = tail + rest;
            i = 0;
            d->raw_len  = 0;
            d->expected = 0;
        }
    }
}

void proto_put_f32(uint8_t *dst, float v)
{
    uint32_t u;
    memcpy(&u, &v, sizeof(u));          /* well-defined type pun */
    dst[0] = (uint8_t)(u);
    dst[1] = (uint8_t)(u >> 8);
    dst[2] = (uint8_t)(u >> 16);
    dst[3] = (uint8_t)(u >> 24);
}

float proto_get_f32(const uint8_t *src)
{
    uint32_t u = (uint32_t)src[0] | ((uint32_t)src[1] << 8) |
                 ((uint32_t)src[2] << 16) | ((uint32_t)src[3] << 24);
    float v;
    memcpy(&v, &u, sizeof(v));
    return v;
}

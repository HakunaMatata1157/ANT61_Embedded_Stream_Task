/**
 * @file  test_proto.c
 * @brief Framing protocol tests: CRC, round trip, error detection, resync.
 */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "proto.h"

/* Collect decoder output. The frame's payload points into the decoder's
 * buffer and is only valid during the callback, so copy it. */
typedef struct { uint8_t type, seq, len; uint8_t payload[PROTO_MAX_PAYLOAD]; } got_t;
static got_t got[64];
static int n_got, n_err;
static proto_err_t last_err;

static void on_frame(void *ctx, const proto_frame_t *f)
{
    (void)ctx;
    if (n_got < 64) {
        got[n_got].type = f->type; got[n_got].seq = f->seq; got[n_got].len = f->len;
        memcpy(got[n_got].payload, f->payload, f->len);
    }
    n_got++;
}
static void on_error(void *ctx, proto_err_t e)          { (void)ctx; n_err++; last_err = e; }

static void reset_sink(void) { n_got = 0; n_err = 0; last_err = PROTO_ERR_NONE; }

static void feed(proto_decoder_t *d, const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) proto_decoder_feed(d, b[i]);
}

static void test_crc(void)
{
    /* Standard check value for CRC-16/CCITT-FALSE */
    CHECK(PROTO_MAX_PAYLOAD >= 60);      /* fits the longest expression */
    CHECK(proto_crc16(PROTO_CRC16_INIT, (const uint8_t *)"123456789", 9) == 0x29B1);
    CHECK(proto_crc16(PROTO_CRC16_INIT, NULL, 0) == 0xFFFF);
}

static void test_roundtrip_all_lengths(void)
{
    proto_decoder_t d;
    uint8_t payload[PROTO_MAX_PAYLOAD], frame[PROTO_MAX_FRAME];
    proto_decoder_init(&d, on_frame, on_error, NULL);

    for (size_t len = 0; len <= PROTO_MAX_PAYLOAD; len++) {
        for (size_t i = 0; i < len; i++) payload[i] = (uint8_t)(i * 37 + len);
        size_t fl = proto_encode(PROTO_MSG_EVAL_REQ, (uint8_t)len, payload, len, frame, sizeof frame);
        CHECK(fl == len + PROTO_OVERHEAD);
        reset_sink();
        feed(&d, frame, fl);
        CHECK_MSG(n_got == 1 && n_err == 0, "len %zu: frames %d errors %d", len, n_got, n_err);
        CHECK(got[0].type == PROTO_MSG_EVAL_REQ && got[0].seq == (uint8_t)len && got[0].len == len);
        CHECK(memcmp(got[0].payload, payload, len) == 0);
    }
    /* encode rejects bad arguments */
    CHECK(proto_encode(1, 0, payload, PROTO_MAX_PAYLOAD + 1, frame, sizeof frame) == 0);
    CHECK(proto_encode(1, 0, payload, 10, frame, 10) == 0);
    CHECK(proto_encode(1, 0, NULL, 3, frame, sizeof frame) == 0);
}

/* Payload made entirely of special bytes: SOF, '\n', 0x00, 0xFF.
 * (The MTRX2700 design ended frames at '\n', which broke on exactly this.) */
static void test_special_bytes_in_payload(void)
{
    proto_decoder_t d;
    uint8_t payload[] = { 0x02, 0x02, 0x0A, 0x00, 0xFF, 0x03, 0x02 };
    uint8_t frame[PROTO_MAX_FRAME];
    proto_decoder_init(&d, on_frame, on_error, NULL);
    size_t fl = proto_encode(0x01, 0x02, payload, sizeof payload, frame, sizeof frame);
    reset_sink();
    feed(&d, frame, fl);
    CHECK(n_got == 1 && n_err == 0);
    CHECK(memcmp(got[0].payload, payload, sizeof payload) == 0);
}

/* Every single-bit error and every 2-bit error within a 16-bit window
 * in a frame must be detected (CRC-16 guarantees both). */
static void test_bit_errors_detected(void)
{
    proto_decoder_t d;
    const char *expr = "-sqrt(2+4.25*8)";
    uint8_t frame[PROTO_MAX_FRAME], bad[PROTO_MAX_FRAME];
    size_t fl = proto_encode(PROTO_MSG_EVAL_REQ, 7, (const uint8_t *)expr, strlen(expr), frame, sizeof frame);
    int undetected = 0;

    /* Bits after the SOF byte (corrupting SOF just means "no frame") */
    for (size_t bit = 8; bit < fl * 8; bit++) {
        memcpy(bad, frame, fl);
        bad[bit / 8] ^= (uint8_t)(1u << (bit % 8));
        proto_decoder_init(&d, on_frame, on_error, NULL);
        reset_sink();
        feed(&d, bad, fl);
        proto_decoder_reset(&d);          /* as the inter-byte timeout would */
        if (n_got != 0) undetected++;
    }
    CHECK_MSG(undetected == 0, "%d single-bit errors undetected", undetected);

    undetected = 0;
    for (size_t b1 = 8; b1 < fl * 8; b1++) {
        for (size_t b2 = b1 + 1; b2 < fl * 8 && b2 < b1 + 16; b2++) {
            memcpy(bad, frame, fl);
            bad[b1 / 8] ^= (uint8_t)(1u << (b1 % 8));
            bad[b2 / 8] ^= (uint8_t)(1u << (b2 % 8));
            proto_decoder_init(&d, on_frame, on_error, NULL);
            reset_sink();
            feed(&d, bad, fl);
            if (n_got != 0 && memcmp(got[0].payload, expr, strlen(expr)) != 0) undetected++;
            if (n_got != 0 && got[0].len != strlen(expr)) undetected++;
        }
    }
    CHECK_MSG(undetected == 0, "%d double-bit errors undetected", undetected);
}

static void test_noise_and_resync(void)
{
    proto_decoder_t d;
    uint8_t a[PROTO_MAX_FRAME], b[PROTO_MAX_FRAME], stream[1024];
    size_t al = proto_encode(1, 1, (const uint8_t *)"1+1", 3, a, sizeof a);
    size_t bl = proto_encode(1, 2, (const uint8_t *)"2*2", 3, b, sizeof b);
    size_t n = 0;

    /* 1. Garbage before, between and after frames is ignored */
    const uint8_t junk[] = { 0x00, 0xFF, 0x55, 0xAA, 0x13 };
    memcpy(stream + n, junk, sizeof junk); n += sizeof junk;
    memcpy(stream + n, a, al); n += al;
    memcpy(stream + n, junk, sizeof junk); n += sizeof junk;
    memcpy(stream + n, b, bl); n += bl;
    proto_decoder_init(&d, on_frame, on_error, NULL);
    reset_sink();
    feed(&d, stream, n);
    CHECK(n_got == 2 && got[0].seq == 1 && got[1].seq == 2);

    /* 2. A stray SOF in the noise starts a bogus frame whose LEN swallows
     *    the real frame. Resync must still find the real frame. */
    n = 0;
    stream[n++] = PROTO_SOF; stream[n++] = 0x01; stream[n++] = 0x00;
    stream[n++] = 20;                               /* bogus LEN */
    memcpy(stream + n, a, al); n += al;             /* real frame inside */
    for (int i = 0; i < 20; i++) stream[n++] = 0x00;
    proto_decoder_init(&d, on_frame, on_error, NULL);
    reset_sink();
    feed(&d, stream, n);
    CHECK_MSG(n_got == 1 && got[0].seq == 1, "hidden frame: got %d", n_got);
    CHECK(n_err >= 1 && last_err == PROTO_ERR_CRC);

    /* 3. LEN larger than the maximum is rejected at once, and the next
     *    frame is still decoded */
    n = 0;
    stream[n++] = PROTO_SOF; stream[n++] = 0x01; stream[n++] = 0x00; stream[n++] = 0xFF;
    memcpy(stream + n, b, bl); n += bl;
    proto_decoder_init(&d, on_frame, on_error, NULL);
    reset_sink();
    feed(&d, stream, n);
    CHECK(n_got == 1 && got[0].seq == 2);
    CHECK(n_err == 1);

    /* 4. Truncated frame + reset (inter-byte timeout) + good frame */
    proto_decoder_init(&d, on_frame, on_error, NULL);
    reset_sink();
    feed(&d, a, al - 3);
    CHECK(proto_decoder_busy(&d));
    CHECK(proto_decoder_reset(&d) == 1);
    CHECK(proto_decoder_reset(&d) == 0);
    feed(&d, b, bl);
    CHECK(n_got == 1 && got[0].seq == 2);
}

static void test_f32(void)
{
    uint8_t b[4];
    proto_put_f32(b, -6.0f);
    /* -6.0f = 0xC0C00000, sent little-endian */
    CHECK(b[0] == 0x00 && b[1] == 0x00 && b[2] == 0xC0 && b[3] == 0xC0);
    CHECK(proto_get_f32(b) == -6.0f);
    proto_put_f32(b, 3.14159f);
    CHECK(proto_get_f32(b) == 3.14159f);
}

/* Fuzz: random byte streams must never crash the decoder, and frames
 * that are reported must always have a valid CRC and length. */
static void test_fuzz(void)
{
    proto_decoder_t d;
    uint64_t s = 99;
    proto_decoder_init(&d, on_frame, on_error, NULL);
    reset_sink();
    for (long i = 0; i < 2000000; i++) {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        uint8_t byte = (uint8_t)(s >> 56);
        if ((s >> 40) % 8 == 0) byte = PROTO_SOF;   /* plenty of SOFs */
        proto_decoder_feed(&d, byte);
    }
    /* Random data occasionally forms a valid frame (CRC collision, about
     * 1 in 65536 candidate frames); it must be rare. */
    printf("  fuzz: %d accidental frames, %d rejected\n", n_got, n_err);
    CHECK(n_err > 1000);
    CHECK(n_got < n_err / 1000 + 10);
}

int main(void)
{
    test_crc();
    test_roundtrip_all_lengths();
    test_special_bytes_in_payload();
    test_bit_errors_detected();
    test_noise_and_resync();
    test_f32();
    test_fuzz();
    CHECK_SUMMARY("proto");
}

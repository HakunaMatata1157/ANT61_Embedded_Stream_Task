/**
 * @file    proto.h
 * @brief   Board-to-board framing protocol (portable C99, no hardware).
 *
 * Frame layout (all fields one byte unless stated):
 *
 *   +-----+------+-----+-----+-------------------+--------+--------+
 *   | SOF | TYPE | SEQ | LEN | PAYLOAD[LEN]      | CRC_HI | CRC_LO |
 *   +-----+------+-----+-----+-------------------+--------+--------+
 *    0x02                      0..PROTO_MAX_PAYLOAD
 *
 *   CRC = CRC-16/CCITT-FALSE over TYPE, SEQ, LEN and PAYLOAD.
 *
 * The frame is length-delimited, not terminator-delimited, so the payload
 * and CRC may contain any byte value (including 0x02, 0x0A, 0x00). The
 * decoder re-synchronises after corruption by rescanning the bytes of a
 * rejected frame for the next SOF, so one bad frame cannot swallow a
 * good frame that follows it. See docs/DESIGN.md (decision D2).
 */
#ifndef PROTO_H
#define PROTO_H

#include <stddef.h>
#include <stdint.h>

#define PROTO_SOF           0x02u
/* 64 bytes: enough for the longest expression (EVAL_MAX_EXPR_LEN = 60)
 * and small enough for the Uno's 2 KB of RAM. */
#ifndef PROTO_MAX_PAYLOAD
#define PROTO_MAX_PAYLOAD   64u
#endif
#define PROTO_HEADER_LEN    4u                       /* SOF TYPE SEQ LEN */
#define PROTO_OVERHEAD      (PROTO_HEADER_LEN + 2u)  /* + CRC16          */
#define PROTO_MAX_FRAME     (PROTO_MAX_PAYLOAD + PROTO_OVERHEAD)

/** Message types. */
typedef enum {
    PROTO_MSG_EVAL_REQ = 0x01, /**< payload: ASCII expression              */
    PROTO_MSG_EVAL_RSP = 0x02, /**< payload: status, err_pos, float32 (LE) */
    PROTO_MSG_PING     = 0x05, /**< payload: empty                         */
    PROTO_MSG_PONG     = 0x06, /**< payload: empty                         */
    PROTO_MSG_NAK      = 0x15  /**< payload: 1 byte reason (proto_nak_t)   */
} proto_msg_t;

/** Reasons carried in a NAK and reported by the decoder. */
typedef enum {
    PROTO_ERR_NONE     = 0,
    PROTO_ERR_CRC      = 1,   /**< checksum mismatch                       */
    PROTO_ERR_LEN      = 2,   /**< LEN field larger than PROTO_MAX_PAYLOAD */
    PROTO_ERR_TYPE     = 3,   /**< unknown message type                    */
    PROTO_ERR_PAYLOAD  = 4,   /**< payload malformed for its type          */
    PROTO_ERR_TIMEOUT  = 5    /**< frame stopped arriving part-way through */
} proto_err_t;

/** Length of an EVAL_RSP payload. */
#define PROTO_EVAL_RSP_LEN  6u

/** A decoded frame. The payload is NOT copied: it points into the
 *  decoder's receive buffer and is valid only during the on_frame callback
 *  (saves 64 bytes of the Uno's RAM). Copy it if you need it later. */
typedef struct {
    uint8_t        type;
    uint8_t        seq;
    uint8_t        len;
    const uint8_t *payload;
    uint16_t       crc;     /**< received CRC, handy for duplicate detection */
} proto_frame_t;

/** Called for each valid frame. */
typedef void (*proto_frame_cb)(void *ctx, const proto_frame_t *frame);
/** Called for each rejected frame (CRC or LEN error). */
typedef void (*proto_error_cb)(void *ctx, proto_err_t err);

/** Byte-at-a-time decoder state. Treat fields as private. */
typedef struct {
    uint8_t        raw[PROTO_MAX_FRAME];  /* bytes of the frame so far  */
    size_t         raw_len;
    size_t         expected;              /* total length once LEN known */
    proto_frame_t  frame;
    proto_frame_cb on_frame;
    proto_error_cb on_error;
    void          *ctx;
} proto_decoder_t;

/** CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF). "123456789" -> 0x29B1. */
uint16_t proto_crc16(uint16_t crc, const uint8_t *data, size_t len);
#define PROTO_CRC16_INIT 0xFFFFu

/**
 * Build a frame into out.
 * @return frame length, or 0 if payload too long or out too small.
 */
size_t proto_encode(uint8_t type, uint8_t seq,
                    const uint8_t *payload, size_t len,
                    uint8_t *out, size_t out_size);

void proto_decoder_init(proto_decoder_t *d, proto_frame_cb on_frame,
                        proto_error_cb on_error, void *ctx);

/** Feed one received byte. May invoke on_frame/on_error zero or more times. */
void proto_decoder_feed(proto_decoder_t *d, uint8_t byte);

/** Discard a partially received frame (e.g. after an inter-byte timeout).
 *  @return 1 if a partial frame was discarded, 0 if the decoder was idle. */
int proto_decoder_reset(proto_decoder_t *d);

/** 1 if the decoder is part-way through a frame. */
int proto_decoder_busy(const proto_decoder_t *d);

/* Helpers for the 32-bit float in EVAL_RSP (explicit little-endian, so the
 * wire format does not depend on the CPU's byte order). */
void  proto_put_f32(uint8_t *dst, float v);
float proto_get_f32(const uint8_t *src);

#endif /* PROTO_H */

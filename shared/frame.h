/* frame.h - packs messages into frames and finds them again in a byte stream.
 *
 *   STX | LEN | SEQ | TYPE | payload (LEN bytes) | CRC high | CRC low | ETX
 *
 * The receiver counts LEN bytes instead of searching for ETX, so the payload may
 * contain any value. The CRC covers LEN, SEQ, TYPE and the payload. */
#ifndef FRAME_H
#define FRAME_H

#include <stdint.h>

#define FRAME_STX          0x02
#define FRAME_ETX          0x03
#define FRAME_MAX_PAYLOAD  80
#define FRAME_OVERHEAD     7
#define FRAME_MAX_SIZE     (FRAME_MAX_PAYLOAD + FRAME_OVERHEAD)
#define FRAME_GAP_MS       50    /* a longer silence inside a frame abandons it */

typedef enum {
    MSG_EVALUATE = 1,   /* A to B: expression text */
    MSG_RESULT   = 2,   /* B to A: result text; also acknowledges the request */
    MSG_ERROR    = 3,   /* B to A: CalcStatus, character position */
    MSG_NAK      = 4    /* B to A: a damaged frame arrived, please resend */
} MessageType;

typedef enum { FRAME_NONE, FRAME_GOOD, FRAME_BAD } FrameEvent;

/* Supplied by each platform: puts a whole frame on the wire. */
typedef void (*SendFunction)(const uint8_t *data, uint8_t length);

typedef struct {
    uint8_t  state;
    uint8_t  count;
    uint16_t crc;
    uint32_t last_byte_ms;
    /* Valid after FRAME_GOOD, until the next byte is fed in. */
    uint8_t  length;
    uint8_t  sequence;
    uint8_t  type;
    uint8_t  payload[FRAME_MAX_PAYLOAD + 1];   /* always null-terminated */
} FrameReceiver;

uint16_t   frame_crc(uint16_t crc, uint8_t byte);
uint8_t    frame_build(uint8_t *out, uint8_t type, uint8_t sequence,
                       const uint8_t *payload, uint8_t length);
void       frame_reset(FrameReceiver *rx);
FrameEvent frame_receive(FrameReceiver *rx, uint8_t byte, uint32_t now_ms);
FrameEvent frame_check_gap(FrameReceiver *rx, uint32_t now_ms);

#endif

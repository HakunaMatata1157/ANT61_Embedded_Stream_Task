#include "frame.h"

#define CRC_START 0xFFFF

enum { WAIT_STX, WAIT_LENGTH, WAIT_SEQUENCE, WAIT_TYPE, WAIT_PAYLOAD,
       WAIT_CRC_HIGH, WAIT_CRC_LOW, WAIT_ETX };

/* CRC-16/CCITT-FALSE, one bit at a time: slower than a table but needs no memory. */
uint16_t frame_crc(uint16_t crc, uint8_t byte)
{
    uint8_t i;
    crc ^= (uint16_t)byte << 8;
    for (i = 0; i < 8; i++) {
        crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

uint8_t frame_build(uint8_t *out, uint8_t type, uint8_t sequence,
                    const uint8_t *payload, uint8_t length)
{
    uint16_t crc = CRC_START;
    uint8_t i;

    if (length > FRAME_MAX_PAYLOAD) return 0;
    out[0] = FRAME_STX;
    out[1] = length;
    out[2] = sequence;
    out[3] = type;
    for (i = 0; i < length; i++) out[4 + i] = payload[i];
    for (i = 1; i < 4 + length; i++) crc = frame_crc(crc, out[i]);
    out[4 + length] = (uint8_t)(crc >> 8);
    out[5 + length] = (uint8_t)crc;
    out[6 + length] = FRAME_ETX;
    return length + FRAME_OVERHEAD;
}

void frame_reset(FrameReceiver *rx)
{
    rx->state = WAIT_STX;
}

static FrameEvent reject(FrameReceiver *rx)
{
    rx->state = WAIT_STX;
    return FRAME_BAD;
}

FrameEvent frame_receive(FrameReceiver *rx, uint8_t byte, uint32_t now_ms)
{
    rx->last_byte_ms = now_ms;

    switch (rx->state) {
    case WAIT_STX:
        if (byte == FRAME_STX) {
            rx->crc = CRC_START;
            rx->state = WAIT_LENGTH;
        }
        return FRAME_NONE;

    case WAIT_LENGTH:
        if (byte > FRAME_MAX_PAYLOAD) return reject(rx);   /* would overrun the buffer */
        rx->length = byte;
        rx->count = 0;
        rx->crc = frame_crc(rx->crc, byte);
        rx->state = WAIT_SEQUENCE;
        return FRAME_NONE;

    case WAIT_SEQUENCE:
        rx->sequence = byte;
        rx->crc = frame_crc(rx->crc, byte);
        rx->state = WAIT_TYPE;
        return FRAME_NONE;

    case WAIT_TYPE:
        rx->type = byte;
        rx->crc = frame_crc(rx->crc, byte);
        rx->state = rx->length ? WAIT_PAYLOAD : WAIT_CRC_HIGH;
        return FRAME_NONE;

    case WAIT_PAYLOAD:
        rx->payload[rx->count++] = byte;
        rx->crc = frame_crc(rx->crc, byte);
        if (rx->count == rx->length) rx->state = WAIT_CRC_HIGH;
        return FRAME_NONE;

    case WAIT_CRC_HIGH:
        if (byte != (uint8_t)(rx->crc >> 8)) return reject(rx);
        rx->state = WAIT_CRC_LOW;
        return FRAME_NONE;

    case WAIT_CRC_LOW:
        if (byte != (uint8_t)rx->crc) return reject(rx);
        rx->state = WAIT_ETX;
        return FRAME_NONE;

    default: /* WAIT_ETX */
        if (byte != FRAME_ETX) return reject(rx);
        rx->state = WAIT_STX;
        rx->payload[rx->length] = '\0';
        return FRAME_GOOD;
    }
}

/* Call regularly. Without this, one lost byte would leave the receiver waiting forever. */
FrameEvent frame_check_gap(FrameReceiver *rx, uint32_t now_ms)
{
    if (rx->state != WAIT_STX && now_ms - rx->last_byte_ms > FRAME_GAP_MS) return reject(rx);
    return FRAME_NONE;
}

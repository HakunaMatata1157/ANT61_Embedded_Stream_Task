#include "requester.h"

void requester_init(Requester *r, SendFunction send, ClockFunction clock_ms)
{
    r->send = send;
    r->clock_ms = clock_ms;
    r->state = REQUEST_IDLE;
    r->fault = FAULT_NONE;
    r->attempts = 0;
    r->sequence = 0;
    frame_reset(&r->rx);
}

static void transmit(Requester *r)
{
    uint8_t last = r->frame_length - 2;     /* low byte of the CRC */

    r->attempts++;
    if (r->fault == FAULT_CORRUPT) {
        r->frame[last] ^= 0x01;
        r->send(r->frame, r->frame_length);
        r->frame[last] ^= 0x01;
    } else if (r->fault != FAULT_DROP) {
        r->send(r->frame, r->frame_length);
    }
    r->fault = FAULT_NONE;
    r->sent_ms = r->clock_ms();
}

static void retry(Requester *r)
{
    if (r->attempts >= MAX_ATTEMPTS) r->state = REQUEST_FAILED;
    else transmit(r);
}

uint8_t requester_start(Requester *r, const char *text, uint8_t length)
{
    if (r->state != REQUEST_IDLE || length == 0 || length > FRAME_MAX_PAYLOAD) return 0;
    r->sequence++;
    r->attempts = 0;
    r->frame_length = frame_build(r->frame, MSG_EVALUATE, r->sequence,
                                  (const uint8_t *)text, length);
    r->state = REQUEST_WAITING;
    transmit(r);
    return 1;
}

void requester_receive(Requester *r, uint8_t byte)
{
    if (r->state != REQUEST_IDLE && r->state != REQUEST_WAITING) return;  /* keep the reply */
    if (frame_receive(&r->rx, byte, r->clock_ms()) != FRAME_GOOD) return;
    if (r->state != REQUEST_WAITING) return;

    if (r->rx.type == MSG_NAK) {
        retry(r);
    } else if (r->rx.sequence != r->sequence) {
        return;                                  /* late reply to an earlier request */
    } else if (r->rx.type == MSG_RESULT) {
        r->state = REQUEST_RESULT;
    } else if (r->rx.type == MSG_ERROR && r->rx.length == 2) {
        r->state = REQUEST_REFUSED;
    }
}

RequestState requester_poll(Requester *r)
{
    RequestState current;

    frame_check_gap(&r->rx, r->clock_ms());
    if (r->state == REQUEST_WAITING && r->clock_ms() - r->sent_ms >= REPLY_TIMEOUT_MS) retry(r);

    current = r->state;
    if (current != REQUEST_WAITING) r->state = REQUEST_IDLE;
    return current;
}

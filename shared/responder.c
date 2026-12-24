#include "responder.h"

/* Every reply is small: a result, or two bytes describing an error. */
static void reply(Responder *r, uint8_t type, uint8_t sequence, const uint8_t *data, uint8_t length)
{
    uint8_t frame[CALC_RESULT_SIZE + FRAME_OVERHEAD];
    r->send(frame, frame_build(frame, type, sequence, data, length));
}

static ResponderEvent handle(Responder *r, FrameEvent event)
{
    float value;
    uint8_t position;

    if (event == FRAME_BAD) {
        reply(r, MSG_NAK, 0, 0, 0);          /* the damaged sequence cannot be trusted */
        return RESPONDER_NAKED;
    }
    if (event != FRAME_GOOD || r->rx.type != MSG_EVALUATE) return RESPONDER_NOTHING;

    /* A repeated request is simply evaluated again: the answer cannot change,
     * so there is no need to remember old replies. */
    r->status = calc_evaluate((const char *)r->rx.payload, &value, &position);
    if (r->status == CALC_OK) {
        uint8_t length = calc_format(value, r->result);
        reply(r, MSG_RESULT, r->rx.sequence, (const uint8_t *)r->result, length);
        return RESPONDER_ANSWERED;
    } else {
        uint8_t error[2];
        error[0] = (uint8_t)r->status;
        error[1] = position;
        reply(r, MSG_ERROR, r->rx.sequence, error, 2);
        return RESPONDER_REFUSED;
    }
}

void responder_init(Responder *r, SendFunction send)
{
    r->send = send;
    r->status = CALC_OK;
    r->result[0] = '\0';
    frame_reset(&r->rx);
}

ResponderEvent responder_receive(Responder *r, uint8_t byte, uint32_t now_ms)
{
    return handle(r, frame_receive(&r->rx, byte, now_ms));
}

ResponderEvent responder_poll(Responder *r, uint32_t now_ms)
{
    return handle(r, frame_check_gap(&r->rx, now_ms));
}

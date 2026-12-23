/**
 * @file    node.c
 * @brief   Request/response layer with retries and duplicate suppression.
 */
#include "node.h"

#include <string.h>

#define NAK_MIN_INTERVAL_MS 50u   /* stop two nodes NAKing each other fast */

/* ------------------------------------------------------------------ */
/* Sending                                                             */
/* ------------------------------------------------------------------ */
static void link_send(node_t *n, const uint8_t *frame, size_t len)
{
    n->io.write(n->io.ctx, frame, len);
    n->stats.frames_tx++;
}

static void send_pending(node_t *n)
{
    n->pend.attempts++;
    n->pend.deadline_ms = n->io.now_ms(n->io.ctx) + NODE_REPLY_TIMEOUT_MS;
    n->pend.fast_armed  = 0;
    link_send(n, n->pend.frame, n->pend.frame_len);
}

/* A NAK or a garbled frame arrived while we wait for a reply. Retry soon
 * instead of waiting for the full timeout, but only ONCE per attempt:
 * one corrupted reply can produce several decode errors (the decoder
 * rescans it), and each must not burn a retry. The short delay lets the
 * rest of a garbled burst arrive before we transmit again. */
static void arm_fast_retry(node_t *n)
{
    if (n->pend.fast_armed) { return; }
    uint32_t soon = n->io.now_ms(n->io.ctx) + NODE_FAST_RETRY_MS;
    if ((int32_t)(soon - n->pend.deadline_ms) < 0) {
        n->pend.deadline_ms = soon;
    }
    n->pend.fast_armed = 1;
}

static void send_nak(node_t *n, uint8_t seq, proto_err_t reason)
{
    /* Rate limit: a burst of line noise should cause one NAK, not dozens,
     * and two nodes must never be able to NAK each other in a fast loop. */
    uint32_t now = n->io.now_ms(n->io.ctx);
    if (n->nak_sent && (uint32_t)(now - n->last_nak_ms) < NAK_MIN_INTERVAL_MS) {
        return;
    }
    n->nak_sent    = 1;
    n->last_nak_ms = now;

    uint8_t frame[PROTO_OVERHEAD + 1];
    uint8_t r = (uint8_t)reason;
    size_t len = proto_encode(PROTO_MSG_NAK, seq, &r, 1, frame, sizeof(frame));
    link_send(n, frame, len);
    n->stats.naks_tx++;
}

/* Give up or try again after a timeout / NAK / garbled reply. */
static void retry_or_fail(node_t *n)
{
    if (n->pend.attempts < NODE_MAX_ATTEMPTS) {
        n->stats.retransmits++;
        send_pending(n);
        return;
    }
    node_reply_t rep;
    memset(&rep, 0, sizeof(rep));
    rep.kind     = NODE_REPLY_TIMEOUT;
    rep.seq      = n->pend.seq;
    rep.attempts = n->pend.attempts;
    rep.rtt_ms   = n->io.now_ms(n->io.ctx) - n->pend.first_sent_ms;
    n->pend.active = 0;                 /* clear BEFORE callback: it may */
    n->stats.requests_failed++;         /* start the next request        */
    if (n->io.on_reply) { n->io.on_reply(n->io.ctx, &rep); }
}

/* ------------------------------------------------------------------ */
/* Responder                                                           */
/* ------------------------------------------------------------------ */
static void handle_request(node_t *n, const proto_frame_t *f)
{
    /* Same request again? Its reply was probably lost: re-send it. */
    if (n->cache.valid && n->cache.req_type == f->type &&
        n->cache.req_seq == f->seq && n->cache.req_crc == f->crc) {
        n->stats.duplicates_served++;
        link_send(n, n->cache.frame, n->cache.frame_len);
        return;
    }

    size_t len = 0;
    if (f->type == PROTO_MSG_EVAL_REQ) {
        const char   *expr = (const char *)f->payload;
        eval_result_t res  = eval_expression(expr, f->len);

        uint8_t body[PROTO_EVAL_RSP_LEN];
        body[0] = (uint8_t)res.status;
        body[1] = (uint8_t)(res.err_pos > 255u ? 255u : res.err_pos);
        proto_put_f32(&body[2], res.value);
        len = proto_encode(PROTO_MSG_EVAL_RSP, f->seq, body, sizeof(body),
                           n->cache.frame, sizeof(n->cache.frame));
        n->stats.requests_served++;
        if (n->io.on_served) { n->io.on_served(n->io.ctx, expr, f->len, &res); }
    } else { /* PING */
        len = proto_encode(PROTO_MSG_PONG, f->seq, NULL, 0,
                           n->cache.frame, sizeof(n->cache.frame));
    }

    n->cache.valid     = 1;
    n->cache.req_type  = f->type;
    n->cache.req_seq   = f->seq;
    n->cache.req_crc   = f->crc;
    n->cache.frame_len = len;
    link_send(n, n->cache.frame, len);
}

/* ------------------------------------------------------------------ */
/* Requester                                                           */
/* ------------------------------------------------------------------ */
static void handle_reply(node_t *n, const proto_frame_t *f)
{
    if (!n->pend.active || f->seq != n->pend.seq || f->type != n->pend.expect_type) {
        n->stats.stale_replies++;       /* late duplicate of an old reply */
        return;
    }
    if (f->type == PROTO_MSG_EVAL_RSP && f->len != PROTO_EVAL_RSP_LEN) {
        n->stats.stale_replies++;       /* malformed: let the timer retry */
        return;
    }

    node_reply_t rep;
    memset(&rep, 0, sizeof(rep));
    rep.seq      = f->seq;
    rep.attempts = n->pend.attempts;
    rep.rtt_ms   = n->io.now_ms(n->io.ctx) - n->pend.first_sent_ms;
    if (f->type == PROTO_MSG_EVAL_RSP) {
        rep.kind           = NODE_REPLY_RESULT;
        rep.result.status  = (eval_status_t)f->payload[0];
        rep.result.err_pos = f->payload[1];
        rep.result.value   = proto_get_f32(&f->payload[2]);
    } else {
        rep.kind = NODE_REPLY_PONG;
    }
    n->pend.active = 0;
    n->stats.requests_ok++;
    if (n->io.on_reply) { n->io.on_reply(n->io.ctx, &rep); }
}

/* ------------------------------------------------------------------ */
/* Decoder callbacks                                                   */
/* ------------------------------------------------------------------ */
static void on_frame(void *ctx, const proto_frame_t *f)
{
    node_t *n = (node_t *)ctx;
    n->stats.frames_rx++;

    switch (f->type) {
    case PROTO_MSG_EVAL_REQ:
    case PROTO_MSG_PING:
        handle_request(n, f);
        break;
    case PROTO_MSG_EVAL_RSP:
    case PROTO_MSG_PONG:
        handle_reply(n, f);
        break;
    case PROTO_MSG_NAK:
        n->stats.naks_rx++;
        if (n->pend.active) { arm_fast_retry(n); }  /* never NAK a NAK */
        break;
    default:
        send_nak(n, f->seq, PROTO_ERR_TYPE);
        break;
    }
}

static void on_error(void *ctx, proto_err_t err)
{
    node_t *n = (node_t *)ctx;
    if (err == PROTO_ERR_CRC) { n->stats.crc_errors++; }
    else                      { n->stats.len_errors++; }

    if (n->pend.active) {
        /* We are waiting for a reply and got garbage: most likely it WAS
         * the reply. Retrying soon is faster than waiting for the timeout. */
        arm_fast_retry(n);
    } else {
        /* We are idle, so the garbage was probably a request: ask the
         * peer to resend. SEQ is unknown (frame was corrupt) so send 0. */
        send_nak(n, 0, err);
    }
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */
void node_init(node_t *n, const node_io_t *io, uint8_t first_seq)
{
    memset(n, 0, sizeof(*n));
    n->io       = *io;
    n->next_seq = first_seq;
    proto_decoder_init(&n->dec, on_frame, on_error, n);
}

void node_rx_bytes(node_t *n, const uint8_t *data, size_t len)
{
    if (len == 0) { return; }
    n->last_rx_ms = n->io.now_ms(n->io.ctx);
    for (size_t i = 0; i < len; i++) {
        proto_decoder_feed(&n->dec, data[i]);
    }
}

void node_poll(node_t *n)
{
    uint32_t now = n->io.now_ms(n->io.ctx);

    if (proto_decoder_busy(&n->dec) &&
        (uint32_t)(now - n->last_rx_ms) > NODE_INTERBYTE_TIMEOUT_MS) {
        proto_decoder_reset(&n->dec);   /* sender stopped mid-frame */
        n->stats.partial_timeouts++;
    }
    if (n->pend.active && (int32_t)(now - n->pend.deadline_ms) >= 0) {
        retry_or_fail(n);   /* wrap-safe comparison of uint32 times */
    }
}

static node_status_t start_request(node_t *n, uint8_t type, uint8_t expect,
                                   const uint8_t *payload, size_t len)
{
    if (n->pend.active) { return NODE_BUSY; }

    n->pend.seq         = n->next_seq++;
    n->pend.expect_type = expect;
    n->pend.attempts    = 0;
    n->pend.frame_len   = proto_encode(type, n->pend.seq, payload, len,
                                       n->pend.frame, sizeof(n->pend.frame));
    if (n->pend.frame_len == 0) { return NODE_BAD_ARG; }

    n->pend.active        = 1;
    n->pend.first_sent_ms = n->io.now_ms(n->io.ctx);
    send_pending(n);
    return NODE_OK;
}

node_status_t node_request_eval(node_t *n, const char *expr, size_t len)
{
    if (expr == NULL) { return NODE_BAD_ARG; }
    if (len > EVAL_MAX_EXPR_LEN) { return NODE_TOO_LONG; }
    return start_request(n, PROTO_MSG_EVAL_REQ, PROTO_MSG_EVAL_RSP,
                         (const uint8_t *)expr, len);
}

node_status_t node_request_ping(node_t *n)
{
    return start_request(n, PROTO_MSG_PING, PROTO_MSG_PONG, NULL, 0);
}

int node_busy(const node_t *n) { return n->pend.active; }

const node_stats_t *node_get_stats(const node_t *n) { return &n->stats; }

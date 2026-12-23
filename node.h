/**
 * @file    node.h
 * @brief   Request/response layer: reliable "evaluate this" over a link.
 *
 * Every board runs the same node, which plays BOTH roles at once:
 *
 *  - Requester: node_request_eval() sends EVAL_REQ, waits for the matching
 *    EVAL_RSP (same SEQ), and retransmits on timeout or NAK up to
 *    NODE_MAX_ATTEMPTS times. Exactly one on_reply() call is made per
 *    request: a result, or NODE_REPLY_TIMEOUT.
 *
 *  - Responder: on EVAL_REQ, evaluates the expression and replies. The
 *    last reply is cached; if the same request arrives again (its reply
 *    was lost, so the requester retried) the cached reply is re-sent
 *    instead of evaluating again.
 *
 * The node knows nothing about UARTs or timers: all I/O goes through the
 * node_io_t function pointers. On the Arduino they are SoftwareSerial and
 * millis(); in tests/ they are an in-memory simulated link with injected
 * faults.
 *
 * Threading: call every node_* function from the same context (the main
 * loop). Do NOT call node_rx_bytes() from an interrupt handler; the ISR
 * should only queue bytes in a ring buffer.
 */
#ifndef NODE_H
#define NODE_H

#include <stddef.h>
#include <stdint.h>

#include "eval.h"
#include "proto.h"

/* Timing for a 9600-baud link (~1.04 ms per byte). The longest exchange
 * is a 66-byte request + 12-byte reply = ~81 ms on the wire. */
#define NODE_REPLY_TIMEOUT_MS   500u  /**< wait per attempt               */
#define NODE_MAX_ATTEMPTS       4u    /**< 1 send + 3 retries             */
#define NODE_INTERBYTE_TIMEOUT_MS 30u /**< gap that aborts a partial frame */
#define NODE_FAST_RETRY_MS      40u   /**< retry delay after NAK / garbage */

typedef enum {
    NODE_OK = 0,
    NODE_BUSY,        /**< a request is already waiting for its reply */
    NODE_TOO_LONG,    /**< expression longer than EVAL_MAX_EXPR_LEN   */
    NODE_BAD_ARG
} node_status_t;

typedef enum {
    NODE_REPLY_RESULT,   /**< result is valid (may itself be an eval error) */
    NODE_REPLY_PONG,     /**< answer to node_request_ping()                 */
    NODE_REPLY_TIMEOUT   /**< no valid reply after NODE_MAX_ATTEMPTS         */
} node_reply_kind_t;

typedef struct {
    node_reply_kind_t kind;
    eval_result_t     result;    /**< for NODE_REPLY_RESULT        */
    uint8_t           seq;
    uint8_t           attempts;  /**< frames sent for this request */
    uint32_t          rtt_ms;    /**< time from first send to reply */
} node_reply_t;

/** Platform hooks. write and now_ms are required; the others are optional. */
typedef struct {
    void     (*write)(void *ctx, const uint8_t *data, size_t len);
    uint32_t (*now_ms)(void *ctx);
    void     (*on_reply)(void *ctx, const node_reply_t *reply);
    /** Responder side: called after this node evaluated a request. */
    void     (*on_served)(void *ctx, const char *expr, size_t len,
                          const eval_result_t *result);
    void     *ctx;
} node_io_t;

/** Counters for diagnostics and tests. */
typedef struct {
    uint32_t frames_rx;
    uint32_t frames_tx;
    uint32_t crc_errors;
    uint32_t len_errors;
    uint32_t partial_timeouts;
    uint32_t retransmits;
    uint32_t naks_tx;
    uint32_t naks_rx;
    uint32_t duplicates_served;  /**< cached reply re-sent           */
    uint32_t stale_replies;      /**< reply with an unexpected SEQ   */
    uint32_t requests_served;
    uint32_t requests_ok;        /**< requester: replies received    */
    uint32_t requests_failed;    /**< requester: gave up             */
} node_stats_t;

/** Node state. Treat as opaque; it is public only so it can be
 *  allocated statically without malloc. */
typedef struct {
    node_io_t       io;
    proto_decoder_t dec;
    node_stats_t    stats;
    uint8_t         next_seq;
    uint32_t        last_rx_ms;
    uint32_t        last_nak_ms;
    int             nak_sent;

    /* requester */
    struct {
        int      active;
        uint8_t  seq;
        uint8_t  expect_type;
        uint8_t  attempts;
        uint32_t first_sent_ms;
        uint32_t deadline_ms;    /* when to retry if no reply         */
        int      fast_armed;     /* deadline already brought forward  */
        uint8_t  frame[PROTO_MAX_FRAME];
        size_t   frame_len;
    } pend;

    /* responder: cache of the last reply, for duplicate requests. Replies
     * are at most 12 bytes (EVAL_RSP), so the cache is sized for that. */
    struct {
        int      valid;
        uint8_t  req_type;
        uint8_t  req_seq;
        uint16_t req_crc;
        uint8_t  frame[PROTO_OVERHEAD + PROTO_EVAL_RSP_LEN];
        size_t   frame_len;
    } cache;
} node_t;

void node_init(node_t *n, const node_io_t *io, uint8_t first_seq);

/** Feed bytes received from the link. */
void node_rx_bytes(node_t *n, const uint8_t *data, size_t len);

/** Call often (every main-loop pass): handles timeouts and retries. */
void node_poll(node_t *n);

node_status_t node_request_eval(node_t *n, const char *expr, size_t len);
node_status_t node_request_ping(node_t *n);

int node_busy(const node_t *n);
const node_stats_t *node_get_stats(const node_t *n);

#endif /* NODE_H */

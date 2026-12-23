/**
 * @file  test_link.c
 * @brief System test: two complete nodes (Board A and Board B) connected
 *        by a simulated serial link that can drop, corrupt, and insert
 *        bytes, with a simulated millisecond clock.
 *
 * This runs exactly the node/proto/eval code that is flashed onto the
 * Arduinos; only node_io_t is different. It checks the end-to-end promise:
 *
 *   every request gets exactly ONE reply, and if that reply is a result,
 *   it is the correct result.
 *
 * Wire timing: 9600 baud 8N1 = 10 bits per byte = ~1 byte per ms, as on
 * the Arduinos' SoftwareSerial link.
 */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "eval.h"
#include "node.h"

#define BYTES_PER_MS 1
#define QCAP 65536

/* ---------- simulated link: one byte queue per direction ---------- */
typedef struct {
    uint8_t  q[QCAP];
    size_t   head, tail;
    double   p_drop, p_flip, p_insert;  /* per-byte fault probabilities */
    uint64_t rng;
    long     dropped, flipped, inserted;
} wire_t;

static double urand(uint64_t *s)
{
    *s = *s * 6364136223846793005ULL + 1442695040888963407ULL;
    return (double)(*s >> 11) / 9007199254740992.0;
}

static void wire_put(wire_t *w, uint8_t b)
{
    if (urand(&w->rng) < w->p_drop)   { w->dropped++;  return; }
    if (urand(&w->rng) < w->p_flip)   { w->flipped++;  b ^= (uint8_t)(1u << (unsigned)(urand(&w->rng) * 8)); }
    w->q[w->tail++ % QCAP] = b;
    if (urand(&w->rng) < w->p_insert) { w->inserted++; w->q[w->tail++ % QCAP] = (uint8_t)(urand(&w->rng) * 256); }
}

static size_t wire_take(wire_t *w, uint8_t *out, size_t max)
{
    size_t n = 0;
    while (n < max && w->head != w->tail) out[n++] = w->q[w->head++ % QCAP];
    return n;
}

/* ---------- board context ---------- */
typedef struct {
    const char *name;
    wire_t     *tx;           /* bytes this board sends go here */
    uint32_t   *clock;
    int         replies;      /* on_reply calls                 */
    node_reply_t last;
    int         served;
} board_t;

static void b_write(void *ctx, const uint8_t *d, size_t n)
{
    board_t *b = (board_t *)ctx;
    for (size_t i = 0; i < n; i++) wire_put(b->tx, d[i]);
}
static uint32_t b_now(void *ctx) { return *((board_t *)ctx)->clock; }
static void b_reply(void *ctx, const node_reply_t *r)
{
    board_t *b = (board_t *)ctx;
    b->replies++;
    b->last = *r;
}
static void b_served(void *ctx, const char *e, size_t n, const eval_result_t *r)
{
    (void)e; (void)n; (void)r;
    ((board_t *)ctx)->served++;
}

typedef struct {
    uint32_t clock;
    wire_t   ab, ba;     /* A->B and B->A */
    board_t  A, B;
    node_t   nA, nB;
} sim_t;

static void sim_init(sim_t *s, double drop, double flip, double insert, uint64_t seed)
{
    memset(s, 0, sizeof(*s));
    s->ab.p_drop = s->ba.p_drop = drop;
    s->ab.p_flip = s->ba.p_flip = flip;
    s->ab.p_insert = s->ba.p_insert = insert;
    s->ab.rng = seed; s->ba.rng = seed * 31 + 7;
    s->A = (board_t){ "A", &s->ab, &s->clock, 0, {0}, 0 };
    s->B = (board_t){ "B", &s->ba, &s->clock, 0, {0}, 0 };
    node_io_t ioA = { b_write, b_now, b_reply, b_served, &s->A };
    node_io_t ioB = { b_write, b_now, b_reply, b_served, &s->B };
    node_init(&s->nA, &ioA, 0);
    node_init(&s->nB, &ioB, 100);
}

/* Advance simulated time by 1 ms: deliver ~1 ms worth of bytes each way. */
static void sim_step(sim_t *s)
{
    uint8_t buf[BYTES_PER_MS];
    size_t n;
    s->clock++;
    n = wire_take(&s->ab, buf, sizeof buf); node_rx_bytes(&s->nB, buf, n);
    n = wire_take(&s->ba, buf, sizeof buf); node_rx_bytes(&s->nA, buf, n);
    node_poll(&s->nA);
    node_poll(&s->nB);
}

/* Run one request from A to B; return 1 if exactly one reply arrived. */
static int run_request(sim_t *s, const char *expr, node_reply_t *out)
{
    int before = s->A.replies;
    CHECK(node_request_eval(&s->nA, expr, strlen(expr)) == NODE_OK);
    for (int t = 0; t < 10000 && s->A.replies == before; t++) sim_step(s);
    /* keep running a little: a late duplicate reply must NOT cause a
     * second on_reply call */
    for (int t = 0; t < 700; t++) sim_step(s);
    *out = s->A.last;
    return s->A.replies - before;
}

static const char *EXPRS[] = {
    "-sqrt(2+4.25*8)", "1+2*3", "(1+2)*3", "sqrt(2)", "1/0", "sqrt(-4)",
    "((1+2)", "2^10", "abs(-7.5)/2", "1e3*1e3", "3.14159*2", "x+1",
    "1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1",  /* 59 chars */
};
#define N_EXPRS (sizeof(EXPRS) / sizeof(EXPRS[0]))

static void check_reply_correct(const char *expr, const node_reply_t *r, int *wrong)
{
    eval_result_t local = eval_expression(expr, strlen(expr));
    if (r->kind != NODE_REPLY_RESULT) return;
    int ok = (r->result.status == local.status) &&
             (local.status != EVAL_OK || r->result.value == local.value);
    if (!ok) {
        (*wrong)++;
        printf("  WRONG RESULT for %s: status %d value %g (want %d %g)\n",
               expr, r->result.status, r->result.value, local.status, local.value);
    }
}

/* Clean link: every request succeeds on the first attempt. */
static void test_clean_link(void)
{
    static sim_t s;
    node_reply_t r;
    int wrong = 0;
    sim_init(&s, 0, 0, 0, 1);
    for (size_t i = 0; i < N_EXPRS; i++) {
        CHECK(run_request(&s, EXPRS[i], &r) == 1);
        CHECK(r.kind == NODE_REPLY_RESULT && r.attempts == 1);
        check_reply_correct(EXPRS[i], &r, &wrong);
    }
    /* the brief's example, exactly */
    run_request(&s, "-sqrt(2+4.25*8)", &r);
    CHECK(r.result.status == EVAL_OK && r.result.value == -6.0f);
    CHECK(wrong == 0);
    CHECK(node_get_stats(&s.nA)->retransmits == 0);
    CHECK(node_get_stats(&s.nB)->crc_errors == 0);

    /* busy: a second request while one is pending is refused */
    CHECK(node_request_eval(&s.nA, "1", 1) == NODE_OK);
    CHECK(node_request_eval(&s.nA, "2", 1) == NODE_BUSY);
    for (int t = 0; t < 100; t++) sim_step(&s);

    /* ping */
    int before = s.A.replies;
    CHECK(node_request_ping(&s.nA) == NODE_OK);
    for (int t = 0; t < 100; t++) sim_step(&s);
    CHECK(s.A.replies == before + 1 && s.A.last.kind == NODE_REPLY_PONG);

    /* argument checks */
    char big[EVAL_MAX_EXPR_LEN + 2];
    memset(big, '1', sizeof big);
    CHECK(node_request_eval(&s.nA, big, sizeof big) == NODE_TOO_LONG);
    CHECK(node_request_eval(&s.nA, NULL, 0) == NODE_BAD_ARG);
}

/* Both boards can be requesters at the same time (symmetric firmware). */
static void test_both_directions(void)
{
    static sim_t s;
    sim_init(&s, 0, 0, 0, 2);
    CHECK(node_request_eval(&s.nA, "2*21", 4) == NODE_OK);
    CHECK(node_request_eval(&s.nB, "sqrt(81)", 8) == NODE_OK);
    for (int t = 0; t < 200; t++) sim_step(&s);
    CHECK(s.A.replies == 1 && s.A.last.result.value == 42.0f);
    CHECK(s.B.replies == 1 && s.B.last.result.value == 9.0f);
}

/* Peer not connected / powered off: request times out after retries. */
static void test_dead_link(void)
{
    static sim_t s;
    node_reply_t r;
    sim_init(&s, 1.0, 0, 0, 3);            /* every byte dropped */
    CHECK(run_request(&s, "1+1", &r) == 1);
    CHECK(r.kind == NODE_REPLY_TIMEOUT);
    CHECK(r.attempts == NODE_MAX_ATTEMPTS);
    CHECK(r.rtt_ms >= NODE_REPLY_TIMEOUT_MS * NODE_MAX_ATTEMPTS);
    CHECK(node_get_stats(&s.nA)->requests_failed == 1);
}

/* Lost reply: B evaluates once; A's retry is answered from B's cache. */
static void test_lost_reply_uses_cache(void)
{
    static sim_t s;
    sim_init(&s, 0, 0, 0, 4);
    CHECK(node_request_eval(&s.nA, "6*7", 3) == NODE_OK);
    /* deliver the request to B by hand, then throw B's reply away
     * before A can read it */
    uint8_t buf[64];
    size_t n = wire_take(&s.ab, buf, sizeof buf);
    s.clock++;
    node_rx_bytes(&s.nB, buf, n);
    CHECK(s.ba.tail > s.ba.head);        /* B did reply ...      */
    s.ba.head = s.ba.tail;               /* ... and it was lost  */
    for (int t = 0; t < 1000 && s.A.replies == 0; t++) sim_step(&s);
    CHECK(s.A.replies == 1 && s.A.last.result.value == 42.0f);
    CHECK(s.A.last.attempts == 2);
    CHECK(s.B.served == 1);                              /* evaluated once */
    CHECK(node_get_stats(&s.nB)->duplicates_served == 1);
}

/* Expected success rate from a simple independent-fault model: a round
 * trip succeeds if none of its bytes is hit; a request fails only if all
 * NODE_MAX_ATTEMPTS round trips fail. */
static double model_success(double p_byte_fault)
{
    double total = 0;
    for (size_t i = 0; i < N_EXPRS; i++) {
        double bytes = (double)(PROTO_OVERHEAD + strlen(EXPRS[i])) +
                       (double)(PROTO_OVERHEAD + PROTO_EVAL_RSP_LEN);
        double p_round = pow(1.0 - p_byte_fault, bytes);
        total += 1.0 - pow(1.0 - p_round, NODE_MAX_ATTEMPTS);
    }
    return total / (double)N_EXPRS;
}

/* Noisy link: sweep fault rates; no wrong answers, ever, and the success
 * rate must be close to what the model predicts. */
static void test_noisy(double drop, double flip, double insert, int n_req)
{
    double model = model_success(drop + flip + insert);
    double min_success = model - 0.03;   /* allow statistical spread */
    static sim_t s;
    node_reply_t r;
    int ok = 0, timeouts = 0, wrong = 0, multi = 0;
    sim_init(&s, drop, flip, insert, 1000 + (uint64_t)(flip * 1e6));

    for (int i = 0; i < n_req; i++) {
        const char *e = EXPRS[(size_t)i % N_EXPRS];
        int nrep = run_request(&s, e, &r);
        if (nrep != 1) multi++;
        if (r.kind == NODE_REPLY_RESULT) { ok++; check_reply_correct(e, &r, &wrong); }
        else timeouts++;
    }
    const node_stats_t *a = node_get_stats(&s.nA), *b = node_get_stats(&s.nB);
    printf("  drop %.3f flip %.3f insert %.3f: model %.1f%%, ", drop, flip, insert, model * 100);
    printf("%d/%d ok, %d timeouts, "
           "retransmits %u, crc errs A=%u B=%u, dup served %u, wrong %d\n",
           ok, n_req, timeouts, a->retransmits,
           a->crc_errors, b->crc_errors, b->duplicates_served, wrong);
    CHECK(wrong == 0);                 /* the important one */
    CHECK(multi == 0);                 /* exactly one reply per request */
    CHECK_MSG(ok >= (int)(min_success * n_req), "success %d/%d below %.0f%%",
              ok, n_req, min_success * 100);
}

int main(void)
{
    test_clean_link();
    test_both_directions();
    test_dead_link();
    test_lost_reply_uses_cache();
    test_noisy(0.001, 0.001, 0.0,   3000);
    test_noisy(0.005, 0.005, 0.002, 3000);
    test_noisy(0.02,  0.02,  0.01,  3000);   /* very hostile */
    test_noisy(0.0,   0.05,  0.0,   3000);   /* bit flips only */
    CHECK_SUMMARY("link");
}

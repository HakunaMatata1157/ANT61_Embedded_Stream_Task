/* requester.h - Board A's side of the link: send, wait, retry, give up. */
#ifndef REQUESTER_H
#define REQUESTER_H

#include "frame.h"

#define REPLY_TIMEOUT_MS 500
#define MAX_ATTEMPTS     4     /* the first try plus three retries */

typedef enum {
    REQUEST_IDLE,
    REQUEST_WAITING,
    REQUEST_RESULT,     /* rx.payload holds the result text */
    REQUEST_REFUSED,    /* rx.payload holds CalcStatus and position */
    REQUEST_FAILED      /* no valid reply after MAX_ATTEMPTS */
} RequestState;

/* Deliberate faults for demonstrating recovery. They affect the first attempt only. */
typedef enum { FAULT_NONE, FAULT_CORRUPT, FAULT_DROP } Fault;

typedef uint32_t (*ClockFunction)(void);

typedef struct {
    SendFunction  send;
    ClockFunction clock_ms;
    FrameReceiver rx;
    RequestState  state;
    Fault         fault;
    uint8_t       attempts;
    uint8_t       sequence;
    uint8_t       frame_length;
    uint8_t       frame[FRAME_MAX_SIZE];
    uint32_t      sent_ms;
} Requester;

void requester_init(Requester *r, SendFunction send, ClockFunction clock_ms);
/* Returns 0 if a request is already waiting or the text is empty or too long. */
uint8_t requester_start(Requester *r, const char *text, uint8_t length);
void requester_receive(Requester *r, uint8_t byte);
/* Call regularly. Returns a finished state exactly once, then REQUEST_IDLE. */
RequestState requester_poll(Requester *r);

#endif

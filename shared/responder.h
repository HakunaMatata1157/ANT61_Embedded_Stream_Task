/* responder.h - Board B's side of the link: check, evaluate, reply. */
#ifndef RESPONDER_H
#define RESPONDER_H

#include "calc.h"
#include "frame.h"

typedef enum { RESPONDER_NOTHING, RESPONDER_ANSWERED, RESPONDER_REFUSED, RESPONDER_NAKED } ResponderEvent;

typedef struct {
    SendFunction send;
    FrameReceiver rx;                       /* rx.payload is the last expression */
    CalcStatus    status;
    char          result[CALC_RESULT_SIZE]; /* text of the last answer */
} Responder;

void responder_init(Responder *r, SendFunction send);
ResponderEvent responder_receive(Responder *r, uint8_t byte, uint32_t now_ms);
ResponderEvent responder_poll(Responder *r, uint32_t now_ms);

#endif

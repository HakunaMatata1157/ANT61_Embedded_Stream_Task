/* Board A (Arduino Uno): takes an expression from the Serial Monitor,
 * sends it to Board B and prints the answer.
 *
 * Wiring:  A pin 11 to B pin 10,  A pin 10 to B pin 11,  GND to GND.
 * Serial Monitor: 9600 baud.
 *
 * Demo commands:  !crc   damage the next request on the wire
 *                 !drop  lose the next request completely
 */
#include <SoftwareSerial.h>
#include <stdint.h>

/* Same code as node_a.ino, wrapped in a namespace. Arduino tools write a prototype
 * for each ordinary function and may place it above the types it uses, which does
 * not compile. They leave functions inside a namespace alone. */
namespace app {

/* ----- shared/calc.h ----- */
/* calc.h - evaluates expressions such as "-sqrt(2+4.25*8)".
 * Plain C with no hardware access, so the same file runs on a PC, an Uno and an STM32. */


#define CALC_MAX_DEPTH   10   /* nested brackets; bounds the stack used by recursion */
#define CALC_RESULT_SIZE 20   /* buffer size needed by calc_format() */

typedef enum {
    CALC_OK = 0,
    CALC_ERR_SYNTAX,
    CALC_ERR_BRACKET,
    CALC_ERR_NAME,
    CALC_ERR_DIV_ZERO,
    CALC_ERR_NEG_SQRT,
    CALC_ERR_OVERFLOW,
    CALC_ERR_DEPTH
} CalcStatus;

/* Evaluates null-terminated text. On success *value holds the result.
 * On failure *position holds the index of the character that caused it. */
CalcStatus calc_evaluate(const char *text, float *value, uint8_t *position);

/* Writes value as text: always a decimal point, up to 7 significant digits,
 * e.g. -6.0, 0.3333333, 1.23456e8. Returns the length. */
uint8_t calc_format(float value, char *out);

/* ----- shared/status_text.h ----- */
/* status_text.h - wording for each CalcStatus. Only Board A needs it. */


const char *calc_status_text(uint8_t status);

/* ----- shared/frame.h ----- */
/* frame.h - packs messages into frames and finds them again in a byte stream.
 *
 *   STX | LEN | SEQ | TYPE | payload (LEN bytes) | CRC high | CRC low | ETX
 *
 * The receiver counts LEN bytes instead of searching for ETX, so the payload may
 * contain any value. The CRC covers LEN, SEQ, TYPE and the payload. */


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

/* ----- shared/requester.h ----- */
/* requester.h - Board A's side of the link: send, wait, retry, give up. */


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

/* ----- shared/blinker.h ----- */
/* blinker.h - flashes an LED a few times without a delay, so the link keeps running. */


#define BLINK_MS 500    /* on time and off time, as in the MTRX2700 integration task */

typedef struct {
    uint8_t  flashes;
    uint32_t start_ms;
} Blinker;

void    blinker_start(Blinker *b, uint8_t flashes, uint32_t now_ms);
uint8_t blinker_level(Blinker *b, uint32_t now_ms);   /* 1 while the LED should be on */

/* ----- shared/status_text.c ----- */
const char *calc_status_text(uint8_t status)
{
    switch (status) {
    case CALC_ERR_SYNTAX:   return "syntax error";
    case CALC_ERR_BRACKET:  return "unmatched bracket";
    case CALC_ERR_NAME:     return "unknown name";
    case CALC_ERR_DIV_ZERO: return "division by zero";
    case CALC_ERR_NEG_SQRT: return "square root of a negative number";
    case CALC_ERR_OVERFLOW: return "number too large";
    case CALC_ERR_DEPTH:    return "too many nested brackets";
    default:                return "unknown error";
    }
}

/* ----- shared/frame.c ----- */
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

/* ----- shared/requester.c ----- */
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

/* ----- shared/blinker.c ----- */
void blinker_start(Blinker *b, uint8_t flashes, uint32_t now_ms)
{
    b->flashes = flashes;
    b->start_ms = now_ms;
}

uint8_t blinker_level(Blinker *b, uint32_t now_ms)
{
    uint32_t phase = (now_ms - b->start_ms) / BLINK_MS;

    if (b->flashes == 0) return 0;
    if (phase >= 2UL * b->flashes) {
        b->flashes = 0;
        return 0;
    }
    return (phase & 1) == 0;
}

/* ===================== Board A sketch ===================== */

const uint8_t LINK_RX_PIN = 10;
const uint8_t LINK_TX_PIN = 11;
const uint8_t STATUS_LED = LED_BUILTIN;
const unsigned long BAUD = 9600;
/* The TinkerCAD Serial Monitor may not send a newline, so a pause also ends a line. */
const unsigned long LINE_PAUSE_MS = 200;

SoftwareSerial boardB(LINK_RX_PIN, LINK_TX_PIN);
Requester requester;
Blinker statusLed;

char line[FRAME_MAX_PAYLOAD + 1];
uint8_t lineLength = 0;
bool lineTooLong = false;
unsigned long lastKeyMs = 0;
unsigned long requestMs = 0;

void sendToB(const uint8_t *data, uint8_t length) { boardB.write(data, length); }
uint32_t clockMs() { return millis(); }

void handleLine()
{
  line[lineLength] = '\0';
  if (lineTooLong) {
    Serial.print(F("Too long: the limit is "));
    Serial.print(FRAME_MAX_PAYLOAD);
    Serial.println(F(" characters"));
  } else if (strcmp(line, "!crc") == 0) {
    requester.fault = FAULT_CORRUPT;
    Serial.println(F("Next request will be damaged"));
  } else if (strcmp(line, "!drop") == 0) {
    requester.fault = FAULT_DROP;
    Serial.println(F("Next request will be lost"));
  } else if (lineLength > 0) {
    Serial.print(F("> "));
    Serial.println(line);
    Serial.flush();                       /* finish printing before using the link */
    requestMs = millis();
    requester_start(&requester, line, lineLength);
  }
  lineLength = 0;
  lineTooLong = false;
}

void readConsole()
{
  while (Serial.available()) {
    char c = Serial.read();
    lastKeyMs = millis();
    if (c == '\n' || c == '\r') {
      handleLine();
      return;
    }
    if (lineLength < FRAME_MAX_PAYLOAD) line[lineLength++] = c;
    else lineTooLong = true;
  }
  if (lineLength > 0 && millis() - lastKeyMs > LINE_PAUSE_MS) handleLine();
}

void printAttempts()
{
  Serial.print(F("   ("));
  Serial.print(requester.attempts);
  Serial.print(requester.attempts == 1 ? F(" attempt, ") : F(" attempts, "));
  Serial.print(millis() - requestMs);
  Serial.println(F(" ms)"));
}

}  /* namespace app */

using namespace app;

void setup()
{
  pinMode(STATUS_LED, OUTPUT);
  Serial.begin(BAUD);
  boardB.begin(BAUD);
  requester_init(&requester, sendToB, clockMs);
  blinker_start(&statusLed, 0, 0);
  Serial.println(F("Board A ready. Type an expression, e.g. -sqrt(2+4.25*8)"));
}

void loop()
{
  while (boardB.available()) requester_receive(&requester, boardB.read());

  switch (requester_poll(&requester)) {
  case REQUEST_IDLE:
    readConsole();
    break;
  case REQUEST_WAITING:
    break;
  case REQUEST_RESULT:
    Serial.print(F("= "));
    Serial.print((const char *)requester.rx.payload);
    printAttempts();
    break;
  case REQUEST_REFUSED:
    Serial.print(F("Error: "));
    Serial.print(calc_status_text(requester.rx.payload[0]));
    Serial.print(F(" at character "));
    Serial.print(requester.rx.payload[1] + 1);
    printAttempts();
    break;
  case REQUEST_FAILED:
    Serial.print(F("No reply from Board B"));
    printAttempts();
    blinker_start(&statusLed, 3, millis());
    break;
  }
  digitalWrite(STATUS_LED, blinker_level(&statusLed, millis()));
}

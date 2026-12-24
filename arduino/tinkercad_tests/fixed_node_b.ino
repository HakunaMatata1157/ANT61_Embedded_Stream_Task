/* Board B (Arduino Uno): receives an expression from Board A,
 * evaluates it and sends back the answer.
 *
 * Wiring:  B pin 10 to A pin 11,  B pin 11 to A pin 10,  GND to GND.
 * Serial Monitor (optional): 9600 baud, shows what was received and sent.
 */
#include <SoftwareSerial.h>
#include <stdint.h>
#include <math.h>

/* Same code as node_b.ino, wrapped in a namespace. Arduino tools write a prototype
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

/* ----- shared/responder.h ----- */
/* responder.h - Board B's side of the link: check, evaluate, reply. */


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

/* ----- shared/blinker.h ----- */
/* blinker.h - flashes an LED a few times without a delay, so the link keeps running. */


#define BLINK_MS 500    /* on time and off time, as in the MTRX2700 integration task */

typedef struct {
    uint8_t  flashes;
    uint32_t start_ms;
} Blinker;

void    blinker_start(Blinker *b, uint8_t flashes, uint32_t now_ms);
uint8_t blinker_level(Blinker *b, uint32_t now_ms);   /* 1 while the LED should be on */

/* used by shared/calc.c */
typedef struct {
    const char *text;
    uint8_t     pos;
    uint8_t     depth;
    uint8_t     error_pos;
    CalcStatus  status;
} Parser;

/* ----- shared/calc.c ----- */

/* Recursive descent parser. Each level handles one precedence:
 *   sum     = product { (+|-) product }
 *   product = signed  { (*|/) signed }
 *   signed  = { +|- } primary
 *   primary = number | "(" sum ")" | "sqrt" "(" sum ")"
 */

static float parse_sum(Parser *p);

static float fail(Parser *p, CalcStatus status, uint8_t pos)
{
    if (p->status == CALC_OK) {       /* keep the first error only */
        p->status    = status;
        p->error_pos = pos;
    }
    return 0.0f;
}

static char peek(Parser *p)
{
    while (p->text[p->pos] == ' ' || p->text[p->pos] == '\t') p->pos++;
    return p->text[p->pos];
}

static uint8_t is_digit(char c) { return c >= '0' && c <= '9'; }

/* Any step that leaves the float range is reported instead of printing "inf". */
static float check_range(Parser *p, float value, uint8_t pos)
{
    if (isinf(value) || isnan(value)) return fail(p, CALC_ERR_OVERFLOW, pos);
    return value;
}

static float scale_by_ten(float value, int16_t exponent)
{
    float power = 1.0f;
    int16_t n = exponent < 0 ? -exponent : exponent;

    /* Two steps for tiny results, so 10^n itself stays in range. */
    if (exponent < -30) {
        value /= 1e30f;
        n -= 30;
    }
    if (n > 60) n = 60;
    while (n-- > 0) power *= 10.0f;
    if (value == 0.0f) return 0.0f;
    return exponent < 0 ? value / power : value * power;
}

static float parse_number(Parser *p)
{
    uint8_t  start = p->pos;
    uint32_t digits = 0;
    int16_t  exponent = 0;
    uint8_t  seen_digit = 0, seen_point = 0;

    for (;; p->pos++) {
        char c = p->text[p->pos];
        if (c == '.' && !seen_point) {
            seen_point = 1;
        } else if (is_digit(c)) {
            seen_digit = 1;
            if (digits < 100000000UL) {            /* 9 digits is more than a float holds */
                digits = digits * 10 + (uint8_t)(c - '0');
                if (seen_point) exponent--;
            } else if (!seen_point) {
                exponent++;
            }
        } else {
            break;
        }
    }
    if (!seen_digit) return fail(p, CALC_ERR_SYNTAX, start);

    /* Optional exponent, so a printed result like 1.5e8 can be typed back in. */
    if (p->text[p->pos] == 'e' || p->text[p->pos] == 'E') {
        int16_t typed = 0;
        uint8_t negative = 0;
        p->pos++;
        if (p->text[p->pos] == '+' || p->text[p->pos] == '-') {
            negative = p->text[p->pos] == '-';
            p->pos++;
        }
        if (!is_digit(p->text[p->pos])) return fail(p, CALC_ERR_SYNTAX, p->pos);
        while (is_digit(p->text[p->pos])) {
            if (typed < 1000) typed = typed * 10 + (p->text[p->pos] - '0');
            p->pos++;
        }
        exponent += negative ? -typed : typed;
    }
    return check_range(p, scale_by_ten((float)digits, exponent), start);
}

/* Parses "( sum )". p->pos must be at the opening bracket. */
static float parse_brackets(Parser *p)
{
    uint8_t open = p->pos;
    float value;

    if (p->depth >= CALC_MAX_DEPTH) return fail(p, CALC_ERR_DEPTH, open);
    p->depth++;
    p->pos++;
    value = parse_sum(p);
    if (p->status != CALC_OK) return 0.0f;
    if (peek(p) != ')') {
        return fail(p, p->text[p->pos] == '\0' ? CALC_ERR_BRACKET : CALC_ERR_SYNTAX, p->pos);
    }
    p->pos++;
    p->depth--;
    return value;
}

static float parse_primary(Parser *p)
{
    char c = peek(p);
    uint8_t start = p->pos;

    if (c == '(') return parse_brackets(p);
    if (is_digit(c) || c == '.') return parse_number(p);

    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
        const char *name = "sqrt";
        float value;
        while (*name && (p->text[p->pos] | 0x20) == *name) {   /* either case */
            p->pos++;
            name++;
        }
        if (*name) return fail(p, CALC_ERR_NAME, start);
        if (peek(p) != '(') return fail(p, CALC_ERR_SYNTAX, p->pos);
        value = parse_brackets(p);
        if (p->status != CALC_OK) return 0.0f;
        if (value < 0.0f) return fail(p, CALC_ERR_NEG_SQRT, start);
        return (float)sqrt(value);
    }
    if (c == ')') return fail(p, p->depth ? CALC_ERR_SYNTAX : CALC_ERR_BRACKET, start);
    return fail(p, CALC_ERR_SYNTAX, start);
}

static float parse_signed(Parser *p)
{
    uint8_t negative = 0;
    char c;
    float value;

    /* A loop, not recursion, so "-----5" cannot use up the stack. */
    while ((c = peek(p)) == '-' || c == '+') {
        if (c == '-') negative = !negative;
        p->pos++;
    }
    value = parse_primary(p);
    return negative ? -value : value;
}

static float parse_product(Parser *p)
{
    float value = parse_signed(p);
    char op;

    while (p->status == CALC_OK && ((op = peek(p)) == '*' || op == '/')) {
        uint8_t op_pos = p->pos++;
        float right = parse_signed(p);
        if (p->status != CALC_OK) break;
        if (op == '/') {
            if (right == 0.0f) return fail(p, CALC_ERR_DIV_ZERO, op_pos);
            value = check_range(p, value / right, op_pos);
        } else {
            value = check_range(p, value * right, op_pos);
        }
    }
    return value;
}

static float parse_sum(Parser *p)
{
    float value = parse_product(p);
    char op;

    while (p->status == CALC_OK && ((op = peek(p)) == '+' || op == '-')) {
        uint8_t op_pos = p->pos++;
        float right = parse_product(p);
        if (p->status != CALC_OK) break;
        value = check_range(p, op == '+' ? value + right : value - right, op_pos);
    }
    return value;
}

CalcStatus calc_evaluate(const char *text, float *value, uint8_t *position)
{
    Parser p;
    float result;

    p.text = text;
    p.pos = 0;
    p.depth = 0;
    p.error_pos = 0;
    p.status = CALC_OK;

    result = parse_sum(&p);
    if (p.status == CALC_OK && peek(&p) != '\0') {
        fail(&p, p.text[p.pos] == ')' ? CALC_ERR_BRACKET : CALC_ERR_SYNTAX, p.pos);
    }
    *position = p.error_pos;
    if (p.status == CALC_OK) *value = result;
    return p.status;
}

/* ---- Number to text. printf("%f") is left out of the Arduino build by default. ---- */

static uint8_t put_unsigned(uint32_t n, char *out)
{
    char reversed[10];
    uint8_t count = 0, i;

    do {
        reversed[count++] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    for (i = 0; i < count; i++) out[i] = reversed[count - 1 - i];
    return count;
}

/* Adding 0.5f and truncating is wrong above 2^23, where floats have no halves. */
static uint32_t round_to_integer(float value)
{
    uint32_t n = (uint32_t)value;

    return value - (float)n >= 0.5f ? n + 1 : n;
}

/* Returns fraction * power, rounded, without rounding on the way: in float maths
 * 1/3 came out as 0.3333334. The fraction is held as an exact 40-bit integer. */
static uint32_t scale_fraction(float fraction, uint64_t power)
{
    float    shifted = fraction * 1048576.0f;                 /* 2^20 */
    uint32_t high = (uint32_t)shifted;
    uint32_t low = (uint32_t)((shifted - (float)high) * 1048576.0f);
    uint64_t fixed = ((uint64_t)high << 20) | low;

    return (uint32_t)((fixed * power + ((uint64_t)1 << 39)) >> 40);
}

/* Writes whole.fraction, where fraction has a fixed number of digits.
 * Trailing zeros are dropped but one decimal is always kept. */
static uint8_t put_decimal(uint32_t whole, uint32_t fraction, uint8_t places, char *out)
{
    uint8_t len = put_unsigned(whole, out);
    uint8_t i;

    out[len++] = '.';
    for (i = places; i > 0; i--) {
        out[len + i - 1] = (char)('0' + fraction % 10);
        fraction /= 10;
    }
    len += places;
    while (out[len - 1] == '0' && out[len - 2] != '.') len--;
    return len;
}

uint8_t calc_format(float value, char *out)
{
    uint8_t len = 0;

    if (value < 0.0f) {
        out[len++] = '-';
        value = -value;
    }

    if (value == 0.0f || (value >= 0.0001f && value < 16777216.0f)) {
        /* Ordinary range. Below 2^24 the whole part converts exactly. */
        uint32_t whole = (uint32_t)value;
        float    fraction = value - (float)whole;
        uint8_t  places = 7;
        uint64_t power = 10000000UL;
        uint32_t limit, scaled, n;

        for (n = whole; n && places > 1; n /= 10) {
            places--;
            power /= 10;
        }
        limit = (uint32_t)power;
        if (whole == 0 && fraction > 0.0f) {       /* leading zeros are not significant */
            float probe = fraction;
            while (probe < 0.1f && places < 10) {
                probe *= 10.0f;
                places++;
                power *= 10;
            }
        }
        scaled = scale_fraction(fraction, power);
        if (places <= 7 && scaled >= limit) {      /* e.g. 1.99999999 rounds up to 2 */
            scaled -= limit;
            whole++;
        }
        len += put_decimal(whole, scaled, places, out + len);
    } else {
        /* Very large or very small: 6 significant digits and an exponent. */
        int8_t exponent = 0;
        uint32_t scaled;

        while (value >= 10.0f) { value /= 10.0f; exponent++; }
        while (value < 1.0f)   { value *= 10.0f; exponent--; }
        scaled = round_to_integer(value * 100000.0f);
        if (scaled >= 1000000UL) {
            scaled /= 10;
            exponent++;
        }
        len += put_decimal(scaled / 100000UL, scaled % 100000UL, 5, out + len);
        out[len++] = 'e';
        if (exponent < 0) {
            out[len++] = '-';
            exponent = -exponent;
        }
        len += put_unsigned((uint32_t)exponent, out + len);
    }
    out[len] = '\0';
    return len;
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

/* ----- shared/responder.c ----- */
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

/* ===================== Board B sketch ===================== */

const uint8_t LINK_RX_PIN = 10;
const uint8_t LINK_TX_PIN = 11;
const uint8_t STATUS_LED = LED_BUILTIN;
const unsigned long BAUD = 9600;

SoftwareSerial boardA(LINK_RX_PIN, LINK_TX_PIN);
Responder responder;
Blinker statusLed;

void sendToA(const uint8_t *data, uint8_t length) { boardA.write(data, length); }

/* The reply has already been sent by now, so logging cannot delay it. */
void report(ResponderEvent event)
{
  switch (event) {
  case RESPONDER_NOTHING:
    return;
  case RESPONDER_ANSWERED:
    Serial.print((const char *)responder.rx.payload);
    Serial.print(F(" = "));
    Serial.println(responder.result);
    break;
  case RESPONDER_REFUSED:
    Serial.print((const char *)responder.rx.payload);
    Serial.print(F(" : error "));
    Serial.println((int)responder.status);
    break;
  case RESPONDER_NAKED:
    Serial.println(F("Damaged frame, asked for a resend"));
    blinker_start(&statusLed, 3, millis());
    break;
  }
}

}  /* namespace app */

using namespace app;

void setup()
{
  pinMode(STATUS_LED, OUTPUT);
  Serial.begin(BAUD);
  boardA.begin(BAUD);
  responder_init(&responder, sendToA);
  blinker_start(&statusLed, 0, 0);
  Serial.println(F("Board B ready"));
}

void loop()
{
  while (boardA.available()) report(responder_receive(&responder, boardA.read(), millis()));
  report(responder_poll(&responder, millis()));
  digitalWrite(STATUS_LED, blinker_level(&statusLed, millis()));
}

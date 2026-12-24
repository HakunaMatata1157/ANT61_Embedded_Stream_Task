#include "calc.h"

#include <math.h>

/* Recursive descent parser. Each level handles one precedence:
 *   sum     = product { (+|-) product }
 *   product = signed  { (*|/) signed }
 *   signed  = { +|- } primary
 *   primary = number | "(" sum ")" | "sqrt" "(" sum ")"
 */
typedef struct {
    const char *text;
    uint8_t     pos;
    uint8_t     depth;
    uint8_t     error_pos;
    CalcStatus  status;
} Parser;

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

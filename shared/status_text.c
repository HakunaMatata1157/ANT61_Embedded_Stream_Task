#include "status_text.h"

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

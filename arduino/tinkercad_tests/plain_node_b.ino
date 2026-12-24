// Board B: evaluates expressions from Board A and sends back the answers.
// Plain version for TinkerCAD: no structs, enums, templates or namespaces.
// Wiring: B10 to A11, B11 to A10, GND to GND.
// Frame: 2, length, sequence, type, text, CRC high, CRC low, 3
// Types: 1 evaluate, 2 result, 3 error, 4 please resend
// Errors: 1 syntax, 2 bracket, 3 name, 4 divide by zero,
//         5 negative root, 6 too large, 7 too many brackets
#include <SoftwareSerial.h>

SoftwareSerial linkPort(10, 11);

byte parsePos = 0;
byte parseDepth = 0;
byte parseError = 0;
byte parseErrorPos = 0;

char answer[20];
byte answerLength = 0;

boolean flashing = false;
unsigned long flashStart = 0;

// Needed because brackets make the parser call itself.
float parseSum();

byte rxState = 0;
byte rxCount = 0;
byte rxLength = 0;
byte rxSequence = 0;
byte rxType = 0;
unsigned int rxCrc = 0;
unsigned long rxTime = 0;
char rxText[81];

unsigned int addCrc(unsigned int crc, byte value) {
  crc = crc ^ ((unsigned int)value << 8);
  for (int i = 0; i < 8; i++) {
    if (crc & 0x8000) {
      crc = (crc << 1) ^ 0x1021;
    } else {
      crc = crc << 1;
    }
  }
  return crc;
}

// Feeds one byte in. Returns 0 for nothing yet, 1 for a good frame, 2 for a damaged one.
int receiveByte(byte value) {
  rxTime = millis();
  if (rxState == 0) {
    if (value == 2) {
      rxCrc = 0xFFFF;
      rxState = 1;
    }
    return 0;
  }
  if (rxState == 1) {
    if (value > 80) {
      rxState = 0;
      return 2;
    }
    rxLength = value;
    rxCount = 0;
    rxCrc = addCrc(rxCrc, value);
    rxState = 2;
    return 0;
  }
  if (rxState == 2) {
    rxSequence = value;
    rxCrc = addCrc(rxCrc, value);
    rxState = 3;
    return 0;
  }
  if (rxState == 3) {
    rxType = value;
    rxCrc = addCrc(rxCrc, value);
    rxState = 4;
    if (rxLength == 0) {
      rxState = 5;
    }
    return 0;
  }
  if (rxState == 4) {
    rxText[rxCount] = value;
    rxCount++;
    rxCrc = addCrc(rxCrc, value);
    if (rxCount == rxLength) {
      rxState = 5;
    }
    return 0;
  }
  if (rxState == 5) {
    if (value != highByte(rxCrc)) {
      rxState = 0;
      return 2;
    }
    rxState = 6;
    return 0;
  }
  if (rxState == 6) {
    if (value != lowByte(rxCrc)) {
      rxState = 0;
      return 2;
    }
    rxState = 7;
    return 0;
  }
  rxState = 0;
  if (value != 3) {
    return 2;
  }
  rxText[rxLength] = 0;
  return 1;
}

// A pause of 50 ms inside a frame means the rest was lost.
int checkGap() {
  if (rxState != 0 && millis() - rxTime > 50) {
    rxState = 0;
    return 2;
  }
  return 0;
}

void startFlashing() {
  flashing = true;
  flashStart = millis();
}

void updateLed() {
  unsigned long phase = (millis() - flashStart) / 500;
  if (phase >= 6) {
    flashing = false;
  }
  if (flashing && phase % 2 == 0) {
    digitalWrite(13, HIGH);
  } else {
    digitalWrite(13, LOW);
  }
}

// Keeps the first error only.
float failAt(byte code, byte position) {
  if (parseError == 0) {
    parseError = code;
    parseErrorPos = position;
  }
  return 0.0;
}

char nextChar() {
  while (rxText[parsePos] == 32 || rxText[parsePos] == 9) {
    parsePos++;
  }
  return rxText[parsePos];
}

boolean digitAt(byte position) {
  return rxText[position] >= 48 && rxText[position] <= 57;
}

float checkRange(float value, byte position) {
  if (value > 3.4028235e38 || value < -3.4028235e38 || value != value) {
    return failAt(6, position);
  }
  return value;
}

float scaleByTen(float value, int exponent) {
  float power = 1.0;
  int n = exponent;
  if (n < 0) {
    n = -n;
  }
  if (exponent < -30) {
    value = value / 1e30;
    n = n - 30;
  }
  if (n > 60) {
    n = 60;
  }
  while (n > 0) {
    power = power * 10.0;
    n--;
  }
  if (value == 0.0) {
    return 0.0;
  }
  if (exponent < 0) {
    return value / power;
  }
  return value * power;
}

float parseNumber() {
  byte start = parsePos;
  unsigned long digits = 0;
  int exponent = 0;
  boolean seenDigit = false;
  boolean seenPoint = false;

  while (true) {
    if (rxText[parsePos] == '.' && !seenPoint) {
      seenPoint = true;
    } else if (digitAt(parsePos)) {
      seenDigit = true;
      if (digits < 100000000) {
        digits = digits * 10 + (rxText[parsePos] - 48);
        if (seenPoint) {
          exponent--;
        }
      } else if (!seenPoint) {
        exponent++;
      }
    } else {
      break;
    }
    parsePos++;
  }
  if (!seenDigit) {
    return failAt(1, start);
  }

  if (rxText[parsePos] == 'e' || rxText[parsePos] == 'E') {
    int typed = 0;
    boolean negative = false;
    parsePos++;
    if (rxText[parsePos] == '+' || rxText[parsePos] == '-') {
      negative = rxText[parsePos] == '-';
      parsePos++;
    }
    if (!digitAt(parsePos)) {
      return failAt(1, parsePos);
    }
    while (digitAt(parsePos)) {
      if (typed < 1000) {
        typed = typed * 10 + (rxText[parsePos] - 48);
      }
      parsePos++;
    }
    if (negative) {
      exponent = exponent - typed;
    } else {
      exponent = exponent + typed;
    }
  }
  return checkRange(scaleByTen((float)digits, exponent), start);
}

float parseBrackets() {
  float value;
  if (parseDepth >= 10) {
    return failAt(7, parsePos);
  }
  parseDepth++;
  parsePos++;
  value = parseSum();
  if (parseError != 0) {
    return 0.0;
  }
  if (nextChar() != ')') {
    if (rxText[parsePos] == 0) {
      return failAt(2, parsePos);
    }
    return failAt(1, parsePos);
  }
  parsePos++;
  parseDepth--;
  return value;
}

// Matches one letter of a name in either case.
boolean takeLetter(char letter) {
  if ((rxText[parsePos] | 32) != letter) {
    return false;
  }
  parsePos++;
  return true;
}

float parsePrimary() {
  char c = nextChar();
  byte start = parsePos;
  float value;

  if (c == '(') {
    return parseBrackets();
  }
  if (digitAt(parsePos) || c == '.') {
    return parseNumber();
  }
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
    if (!(takeLetter('s') && takeLetter('q') && takeLetter('r') && takeLetter('t'))) {
      return failAt(3, start);
    }
    if (nextChar() != '(') {
      return failAt(1, parsePos);
    }
    value = parseBrackets();
    if (parseError != 0) {
      return 0.0;
    }
    if (value < 0.0) {
      return failAt(5, start);
    }
    return sqrt(value);
  }
  if (c == ')' && parseDepth == 0) {
    return failAt(2, start);
  }
  return failAt(1, start);
}

float parseSigned() {
  boolean negative = false;
  float value;
  while (nextChar() == '-' || nextChar() == '+') {
    if (nextChar() == '-') {
      negative = !negative;
    }
    parsePos++;
  }
  value = parsePrimary();
  if (negative) {
    return -value;
  }
  return value;
}

float parseProduct() {
  float value = parseSigned();
  while (parseError == 0 && (nextChar() == '*' || nextChar() == '/')) {
    char op = nextChar();
    byte opPos = parsePos;
    float right;
    parsePos++;
    right = parseSigned();
    if (parseError != 0) {
      return 0.0;
    }
    if (op == '/') {
      if (right == 0.0) {
        return failAt(4, opPos);
      }
      value = checkRange(value / right, opPos);
    } else {
      value = checkRange(value * right, opPos);
    }
  }
  return value;
}

float parseSum() {
  float value = parseProduct();
  while (parseError == 0 && (nextChar() == '+' || nextChar() == '-')) {
    char op = nextChar();
    byte opPos = parsePos;
    float right;
    parsePos++;
    right = parseProduct();
    if (parseError != 0) {
      return 0.0;
    }
    if (op == '+') {
      value = checkRange(value + right, opPos);
    } else {
      value = checkRange(value - right, opPos);
    }
  }
  return value;
}

float evaluate() {
  float value;
  parsePos = 0;
  parseDepth = 0;
  parseError = 0;
  parseErrorPos = 0;
  value = parseSum();
  if (parseError == 0 && nextChar() != 0) {
    if (rxText[parsePos] == ')') {
      failAt(2, parsePos);
    } else {
      failAt(1, parsePos);
    }
  }
  return value;
}

void addChar(char c) {
  answer[answerLength] = c;
  answerLength++;
  answer[answerLength] = 0;
}

void addWhole(unsigned long n) {
  unsigned long divisor = 1;
  while (n / divisor >= 10) {
    divisor = divisor * 10;
  }
  while (divisor > 0) {
    addChar(48 + (n / divisor) % 10);
    divisor = divisor / 10;
  }
}

// Trailing zeros are dropped but one decimal is always kept.
void addDecimal(unsigned long whole, unsigned long fraction, byte places) {
  addWhole(whole);
  addChar('.');
  for (int i = places - 1; i >= 0; i--) {
    answer[answerLength + i] = 48 + fraction % 10;
    fraction = fraction / 10;
  }
  answerLength = answerLength + places;
  while (answer[answerLength - 1] == 48 && answer[answerLength - 2] != '.') {
    answerLength--;
  }
  answer[answerLength] = 0;
}

// Returns the first digits of a fraction, rounded. The fraction is held as two
// whole numbers of 20 bits, because float maths turned 1/3 into 0.3333334.
unsigned long fractionDigits(float fraction, byte places) {
  float shifted = fraction * 1048576.0;
  unsigned long high = (unsigned long)shifted;
  unsigned long low = (unsigned long)((shifted - (float)high) * 1048576.0);
  unsigned long digits = 0;
  for (int i = 0; i < places; i++) {
    low = low * 10;
    high = high * 10 + low / 1048576;
    low = low % 1048576;
    digits = digits * 10 + high / 1048576;
    high = high % 1048576;
  }
  if (high >= 524288) {
    digits++;
  }
  return digits;
}

void formatAnswer(float value) {
  answerLength = 0;
  if (value < 0.0) {
    addChar('-');
    value = -value;
  }
  if (value == 0.0 || (value >= 0.0001 && value < 16777216.0)) {
    unsigned long whole = (unsigned long)value;
    float fraction = value - (float)whole;
    byte places = 7;
    unsigned long limit = 10000000;
    unsigned long n = whole;
    unsigned long digits;
    while (n > 0 && places > 1) {
      places--;
      limit = limit / 10;
      n = n / 10;
    }
    if (whole == 0 && fraction > 0.0) {
      float probe = fraction;
      while (probe < 0.1 && places < 10) {
        probe = probe * 10.0;
        places++;
      }
    }
    digits = fractionDigits(fraction, places);
    if (places <= 7 && digits >= limit) {
      digits = digits - limit;
      whole++;
    }
    addDecimal(whole, digits, places);
  } else {
    int exponent = 0;
    float shifted;
    unsigned long digits;
    while (value >= 10.0) {
      value = value / 10.0;
      exponent++;
    }
    while (value < 1.0) {
      value = value * 10.0;
      exponent--;
    }
    shifted = value * 100000.0;
    digits = (unsigned long)shifted;
    if (shifted - (float)digits >= 0.5) {
      digits++;
    }
    if (digits >= 1000000) {
      digits = digits / 10;
      exponent++;
    }
    addDecimal(digits / 100000, digits % 100000, 5);
    addChar('e');
    if (exponent < 0) {
      addChar('-');
      exponent = -exponent;
    }
    addWhole(exponent);
  }
}

// Sends the text held in answer.
void sendReply(byte type, byte replySequence) {
  unsigned int crc = 0xFFFF;
  crc = addCrc(crc, answerLength);
  crc = addCrc(crc, replySequence);
  crc = addCrc(crc, type);
  for (int i = 0; i < answerLength; i++) {
    crc = addCrc(crc, answer[i]);
  }
  linkPort.write((byte)2);
  linkPort.write(answerLength);
  linkPort.write(replySequence);
  linkPort.write(type);
  for (int i = 0; i < answerLength; i++) {
    linkPort.write((byte)answer[i]);
  }
  linkPort.write((byte)highByte(crc));
  linkPort.write((byte)lowByte(crc));
  linkPort.write((byte)3);
}

void handleResult(int event) {
  float value;
  if (event == 2) {
    answerLength = 0;
    sendReply(4, 0);
    Serial.println("Damaged frame, asked for a resend");
    startFlashing();
    return;
  }
  if (event != 1 || rxType != 1) {
    return;
  }
  value = evaluate();
  if (parseError == 0) {
    formatAnswer(value);
    sendReply(2, rxSequence);
    Serial.print(rxText);
    Serial.print(" = ");
    Serial.println(answer);
  } else {
    answer[0] = parseError;
    answer[1] = parseErrorPos;
    answerLength = 2;
    sendReply(3, rxSequence);
    Serial.print(rxText);
    Serial.print(" : error ");
    Serial.println(parseError);
  }
}

void setup() {
  pinMode(13, OUTPUT);
  Serial.begin(9600);
  linkPort.begin(9600);
  Serial.println("Board B ready");
}

void loop() {
  while (linkPort.available() > 0) {
    handleResult(receiveByte(linkPort.read()));
  }
  handleResult(checkGap());
  updateLed();
}

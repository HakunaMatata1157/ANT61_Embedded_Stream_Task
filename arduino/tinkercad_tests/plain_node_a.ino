// Board A: sends an expression to Board B and prints the answer.
// Plain version for TinkerCAD: no structs, enums, templates or namespaces.
// Wiring: A11 to B10, A10 to B11, GND to GND.
// Frame: 2, length, sequence, type, text, CRC high, CRC low, 3
// Types: 1 evaluate, 2 result, 3 error, 4 please resend
#include <SoftwareSerial.h>

SoftwareSerial linkPort(10, 11);

char inputLine[81];
byte inputLength = 0;
boolean inputTooLong = false;
unsigned long lastKeyTime = 0;

boolean waiting = false;
byte attempts = 0;
byte sequence = 0;
byte sentLength = 0;
int fault = 0;
unsigned long sentTime = 0;
unsigned long requestTime = 0;

boolean flashing = false;
unsigned long flashStart = 0;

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

void sendRequest() {
  unsigned int crc = 0xFFFF;
  byte lowPart;

  attempts++;
  crc = addCrc(crc, sentLength);
  crc = addCrc(crc, sequence);
  crc = addCrc(crc, 1);
  for (int i = 0; i < sentLength; i++) {
    crc = addCrc(crc, inputLine[i]);
  }
  lowPart = lowByte(crc);
  if (fault == 1) {
    lowPart = lowPart ^ 1;
  }
  if (fault != 2) {
    linkPort.write((byte)2);
    linkPort.write(sentLength);
    linkPort.write(sequence);
    linkPort.write((byte)1);
    for (int i = 0; i < sentLength; i++) {
      linkPort.write((byte)inputLine[i]);
    }
    linkPort.write((byte)highByte(crc));
    linkPort.write(lowPart);
    linkPort.write((byte)3);
  }
  fault = 0;
  sentTime = millis();
}

void printAttempts() {
  Serial.print("   (");
  Serial.print(attempts);
  if (attempts == 1) {
    Serial.print(" attempt, ");
  } else {
    Serial.print(" attempts, ");
  }
  Serial.print(millis() - requestTime);
  Serial.println(" ms)");
}

void finishRequest() {
  waiting = false;
  inputLength = 0;
}

void retryRequest() {
  if (attempts < 4) {
    sendRequest();
    return;
  }
  Serial.print("No reply from Board B");
  printAttempts();
  finishRequest();
  startFlashing();
}

void printError(int code) {
  if (code == 1) Serial.print("syntax error");
  else if (code == 2) Serial.print("unmatched bracket");
  else if (code == 3) Serial.print("unknown name");
  else if (code == 4) Serial.print("division by zero");
  else if (code == 5) Serial.print("square root of a negative number");
  else if (code == 6) Serial.print("number too large");
  else if (code == 7) Serial.print("too many nested brackets");
  else Serial.print("unknown error");
}

void handleFrame() {
  if (!waiting) {
    return;
  }
  if (rxType == 4) {
    retryRequest();
    return;
  }
  if (rxSequence != sequence) {
    return;
  }
  if (rxType == 2) {
    Serial.print("= ");
    Serial.print(rxText);
    printAttempts();
    finishRequest();
  } else if (rxType == 3 && rxLength == 2) {
    Serial.print("Error: ");
    printError(rxText[0]);
    Serial.print(" at character ");
    Serial.print(rxText[1] + 1);
    printAttempts();
    finishRequest();
  }
}

void handleLine() {
  inputLine[inputLength] = 0;
  if (inputTooLong) {
    Serial.println("Too long: the limit is 80 characters");
    inputLength = 0;
  } else if (strcmp(inputLine, "!crc") == 0) {
    fault = 1;
    Serial.println("Next request will be damaged");
    inputLength = 0;
  } else if (strcmp(inputLine, "!drop") == 0) {
    fault = 2;
    Serial.println("Next request will be lost");
    inputLength = 0;
  } else if (inputLength > 0) {
    Serial.print("> ");
    Serial.println(inputLine);
    Serial.flush();
    sentLength = inputLength;
    sequence++;
    attempts = 0;
    waiting = true;
    requestTime = millis();
    sendRequest();
  }
  inputTooLong = false;
}

// A pause of 200 ms also ends a line, in case no newline is sent.
void readKeyboard() {
  while (Serial.available() > 0) {
    char c = Serial.read();
    lastKeyTime = millis();
    if (c == 10 || c == 13) {
      handleLine();
      return;
    }
    if (inputLength < 80) {
      inputLine[inputLength] = c;
      inputLength++;
    } else {
      inputTooLong = true;
    }
  }
  if (inputLength > 0 && millis() - lastKeyTime > 200) {
    handleLine();
  }
}

void setup() {
  pinMode(13, OUTPUT);
  Serial.begin(9600);
  linkPort.begin(9600);
  Serial.println("Board A ready. Type an expression, e.g. -sqrt(2+4.25*8)");
}

void loop() {
  while (linkPort.available() > 0) {
    if (receiveByte(linkPort.read()) == 1) {
      handleFrame();
    }
  }
  checkGap();
  if (waiting) {
    if (millis() - sentTime >= 500) {
      retryRequest();
    }
  } else {
    readKeyboard();
  }
  updateLed();
}

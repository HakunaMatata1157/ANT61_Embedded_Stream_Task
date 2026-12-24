/* Board B (Arduino Uno): receives an expression from Board A,
 * evaluates it and sends back the answer.
 *
 * Wiring:  B pin 10 to A pin 11,  B pin 11 to A pin 10,  GND to GND.
 * Serial Monitor (optional): 9600 baud, shows what was received and sent.
 */
#include <SoftwareSerial.h>

//@SHARED calc frame responder blinker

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

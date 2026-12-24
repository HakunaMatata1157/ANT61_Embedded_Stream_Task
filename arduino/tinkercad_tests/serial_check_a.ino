// Board A: checks SoftwareSerial. Use with serial_check_b on Board B.
// Sends 1 byte, then 20 bytes in a row, and counts what comes back.
#include <SoftwareSerial.h>

SoftwareSerial linkPort(10, 11);
int amount = 1;
int good = 0;
int bad = 0;
int value = 0;
unsigned long start = 0;

void setup() {
  Serial.begin(9600);
  linkPort.begin(9600);
  delay(500);
}

void loop() {
  while (linkPort.available() > 0) {
    linkPort.read();
  }
  good = 0;
  bad = 0;
  for (int i = 0; i < amount; i++) {
    linkPort.write((byte)(65 + i));
  }
  start = millis();
  while (millis() - start < 500) {
    if (linkPort.available() > 0) {
      value = linkPort.read();
      if (value == 65 + good + bad) {
        good++;
      } else {
        bad++;
      }
    }
  }
  Serial.print("A: sent ");
  Serial.print(amount);
  Serial.print(", came back correct ");
  Serial.print(good);
  Serial.print(", wrong ");
  Serial.println(bad);
  if (amount == 1) {
    amount = 20;
  } else {
    amount = 1;
  }
  delay(1000);
}

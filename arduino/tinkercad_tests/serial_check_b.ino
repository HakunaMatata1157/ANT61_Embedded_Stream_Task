// Board B: use with serial_check_a on Board A.
// Waits for a pause, prints what arrived, then sends it back.
#include <SoftwareSerial.h>

SoftwareSerial linkPort(10, 11);
char received[41];
int count = 0;
unsigned long lastByte = 0;

void setup() {
  Serial.begin(9600);
  linkPort.begin(9600);
  Serial.println("B: ready");
}

void loop() {
  if (linkPort.available() > 0) {
    char c = linkPort.read();
    lastByte = millis();
    if (count < 40) {
      received[count] = c;
      count++;
    }
  }
  if (count > 0 && millis() - lastByte > 50) {
    for (int i = 0; i < count; i++) {
      linkPort.write((byte)received[i]);
    }
    received[count] = 0;
    Serial.print("B: received ");
    Serial.print(count);
    Serial.print(": ");
    Serial.println(received);
    count = 0;
  }
}

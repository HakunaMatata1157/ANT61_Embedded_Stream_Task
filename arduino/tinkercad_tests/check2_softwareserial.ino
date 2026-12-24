#include <SoftwareSerial.h>

SoftwareSerial linkPort(10, 11);

void setup()
{
  Serial.begin(9600);
  linkPort.begin(9600);
}

void loop()
{
  Serial.println("CHECK 2 OK");
  delay(1000);
}

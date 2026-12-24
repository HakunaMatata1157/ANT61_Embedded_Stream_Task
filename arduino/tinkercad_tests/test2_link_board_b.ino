/* TEST 2, BOARD B - use with test2_link_board_a.ino on Board A.
 * If this prints "Heard Board A" but Board A prints "No reply",
 * check the wire from B pin 11 to A pin 10.
 * If this prints "Heard nothing", check A pin 11 to B pin 10, and GND to GND.
 */
#include <SoftwareSerial.h>

SoftwareSerial link(10, 11);   /* RX, TX */
unsigned long lastHeard = 0;

void setup()
{
  Serial.begin(9600);
  link.begin(9600);
  Serial.println("TEST 2 Board B started");
}

void loop()
{
  if (link.available() && link.read() == 'P') {
    link.write('K');
    Serial.println("Heard Board A, replied");
    lastHeard = millis();
  }
  if (millis() - lastHeard > 3000) {
    Serial.println("Heard nothing for 3 seconds");
    lastHeard = millis();
  }
}

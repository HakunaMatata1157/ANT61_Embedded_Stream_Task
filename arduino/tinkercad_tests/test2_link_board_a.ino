/* TEST 2, BOARD A - use with test2_link_board_b.ino on Board B.
 * Checks the SoftwareSerial library and all three wires.
 * Expected: "TEST 2 OK: Board B replied" once a second.
 */
#include <SoftwareSerial.h>

SoftwareSerial link(10, 11);   /* RX, TX */

void setup()
{
  Serial.begin(9600);
  link.begin(9600);
  Serial.println("TEST 2 Board A started");
}

void loop()
{
  while (link.available()) link.read();      /* forget anything old */
  link.write('P');
  delay(200);

  if (!link.available()) {
    Serial.println("No reply: look at Board B's Serial Monitor");
  } else if (link.read() == 'K') {
    Serial.println("TEST 2 OK: Board B replied");
  } else {
    Serial.println("Wrong byte received: check both boards run test 2");
  }
  delay(800);
}

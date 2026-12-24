/* TEST 1 - paste into BOTH boards.
 * No libraries at all. Checks that each board accepts new code and compiles.
 * Expected on each Serial Monitor: "TEST 1 OK" once a second, and a blinking LED.
 */
unsigned long count = 0;

void setup()
{
  pinMode(13, OUTPUT);
  Serial.begin(9600);
  Serial.print("Compiler version: ");
  Serial.println(__VERSION__);
  Serial.print("Arduino version: ");
  Serial.println(ARDUINO);
}

void loop()
{
  digitalWrite(13, count % 2);
  Serial.print("TEST 1 OK ");
  Serial.println(count++);
  delay(1000);
}

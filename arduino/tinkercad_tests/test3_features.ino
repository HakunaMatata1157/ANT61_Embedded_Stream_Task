/* TEST 3 - paste into Board A, with test 1 on Board B.
 * Uses the less common features of the real sketches, but no custom types.
 * Expected: "TEST 3 OK".
 */
#include <SoftwareSerial.h>
#include <stdint.h>
#include <math.h>

SoftwareSerial link(10, 11);
volatile float four = 4.0f;
volatile uint32_t big = 3000000000UL;

static uint8_t checkMaths(float value, uint32_t number)
{
  uint64_t wide = (uint64_t)number * 1000;
  if (isinf(value) || isnan(value)) return 0;
  return (float)sqrt(value) == 2.0f && (uint32_t)(wide >> 32) == 698;
}

void setup()
{
  const uint8_t bytes[2] = { 1, 2 };
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(9600);
  link.begin(9600);
  link.write(bytes, 2);
  if (checkMaths(four, big)) Serial.println(F("TEST 3 OK"));
  else Serial.println(F("TEST 3: compiled, but the maths is wrong"));
}

void loop() {}

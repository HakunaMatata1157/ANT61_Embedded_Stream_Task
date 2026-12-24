/* TEST 4 - paste into Board A, with test 1 on Board B.
 * The main suspect. The code is valid, but its functions use types that are
 * defined in the sketch, exactly as node_a.ino and node_b.ino do.
 *
 * "invalid header file" here = this is the cause. Go to the fixed sketches.
 * "TEST 4 OK"                = this is not the cause.
 */
typedef enum { COLOUR_RED, COLOUR_GREEN } Colour;

typedef struct {
  int value;
} Box;

Colour pickColour(Box *box)
{
  return box->value > 5 ? COLOUR_GREEN : COLOUR_RED;
}

void setup()
{
  Box box;
  box.value = 7;
  Serial.begin(9600);
  if (pickColour(&box) == COLOUR_GREEN) Serial.println("TEST 4 OK");
}

void loop() {}

// Board A: checks the wires without any library.
// Use with wire_check_b on Board B, which answers with the opposite level.
int whenLow = 0;
int whenHigh = 0;

void setup() {
  Serial.begin(9600);
  pinMode(10, INPUT_PULLUP);
  pinMode(11, OUTPUT);
}

void loop() {
  digitalWrite(11, LOW);
  delay(500);
  whenLow = digitalRead(10);
  digitalWrite(11, HIGH);
  delay(500);
  whenHigh = digitalRead(10);

  if (whenLow == HIGH && whenHigh == LOW) {
    Serial.println("A: WIRES OK");
  } else if (whenLow == LOW && whenHigh == HIGH) {
    Serial.println("A: pin 11 is joined to pin 10 on this same board");
  } else {
    Serial.println("A: no answer on pin 10");
  }
}

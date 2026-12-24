// Board B: use with wire_check_a on Board A.
int level = 0;
int lastLevel = 0;
unsigned long lastChange = 0;
unsigned long lastPrint = 0;

void setup() {
  Serial.begin(9600);
  pinMode(10, INPUT_PULLUP);
  pinMode(11, OUTPUT);
}

void loop() {
  level = digitalRead(10);
  if (level == HIGH) {
    digitalWrite(11, LOW);
  } else {
    digitalWrite(11, HIGH);
  }
  if (level != lastLevel) {
    lastLevel = level;
    lastChange = millis();
  }
  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();
    if (millis() - lastChange > 900) {
      Serial.println("B: nothing arriving on pin 10");
    } else {
      Serial.println("B: signal arriving on pin 10");
    }
  }
}

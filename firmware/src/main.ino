// ============================================
//   LASER INTRUDER DETECTION SYSTEM
//   ESP32 + Laser Sensor + LED + Buzzer
//   Version: 1.0.0
// ============================================
#include "config.h"

void setup() {
  Serial.begin(BAUD_RATE);
  pinMode(SENSOR_PIN, INPUT);
  pinMode(LED_PIN,    OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(LED_PIN,    LOW);
  digitalWrite(BUZZER_PIN, LOW);
  Serial.println("=== Laser Intruder Detection System Ready ===");
}

void loop() {
  int sensorValue = digitalRead(SENSOR_PIN);
  if (sensorValue == LOW) {
    Serial.println("INTRUDER DETECTED!");
    digitalWrite(LED_PIN, HIGH);
    tone(BUZZER_PIN, BEEP_FREQ);
    delay(ALERT_DURATION);
    digitalWrite(LED_PIN, LOW);
    noTone(BUZZER_PIN);
    delay(200);
  } else {
    digitalWrite(LED_PIN, LOW);
    noTone(BUZZER_PIN);
  }
}

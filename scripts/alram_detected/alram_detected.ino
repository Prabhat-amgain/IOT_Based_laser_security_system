const int LDR_PIN = 34;
const int BUZZER_PIN = 18;

const int RED_LED = 19;
const int GREEN_LED = 21;

const int THRESHOLD = 2000;

// Timing
const unsigned long ALARM_DURATION = 5000;
const unsigned long COOLDOWN_SOUND_DURATION = 3000;
const unsigned long COOLDOWN_DURATION = 3000;

// States
enum State {
  IDLE,
  ALARM,
  COOLDOWN_SOUND,
  COOLDOWN_WAIT,
  REARM_BEEP
};

State currentState = IDLE;

// Timers
unsigned long stateStartTime = 0;
unsigned long blinkTimer = 0;
bool greenBlinkState = false;

// Beep control
int beepCount = 0;
bool buzzerState = false;

// ---------------- SENSOR ----------------
bool isBeamBroken() {
  return analogRead(LDR_PIN) > THRESHOLD;
}

// ---------------- SETUP ----------------
void setup() {
  Serial.begin(115200);

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);

  digitalWrite(BUZZER_PIN, LOW);
}

// ---------------- LOOP ----------------
void loop() {

  switch (currentState) {

    // ================= IDLE =================
    case IDLE:

      digitalWrite(RED_LED, LOW);
      digitalWrite(GREEN_LED, HIGH);
      digitalWrite(BUZZER_PIN, LOW);

      if (isBeamBroken()) {
        Serial.println("INTRUSION DETECTED!");
        currentState = ALARM;
        stateStartTime = millis();
      }

      break;

    // ================= ALARM =================
    case ALARM:

      digitalWrite(GREEN_LED, LOW);
      digitalWrite(RED_LED, HIGH);

      // siren
      if ((millis() / 100) % 2 == 0)
        digitalWrite(BUZZER_PIN, HIGH);
      else
        digitalWrite(BUZZER_PIN, LOW);

      if (millis() - stateStartTime >= ALARM_DURATION) {
        digitalWrite(BUZZER_PIN, LOW);

        currentState = COOLDOWN_SOUND;
        stateStartTime = millis();
      }

      break;

    // ================= COOLDOWN SOUND =================
    case COOLDOWN_SOUND:

      digitalWrite(RED_LED, LOW);

      // GREEN BLINK
      if (millis() - blinkTimer >= 300) {
        blinkTimer = millis();
        greenBlinkState = !greenBlinkState;
        digitalWrite(GREEN_LED, greenBlinkState);
      }

      digitalWrite(BUZZER_PIN, HIGH);

      if (millis() - stateStartTime >= COOLDOWN_SOUND_DURATION) {
        digitalWrite(BUZZER_PIN, LOW);

        currentState = COOLDOWN_WAIT;
        stateStartTime = millis();
      }

      break;

    // ================= COOLDOWN WAIT =================
    case COOLDOWN_WAIT:

      digitalWrite(RED_LED, LOW);

      // GREEN BLINK
      if (millis() - blinkTimer >= 300) {
        blinkTimer = millis();
        greenBlinkState = !greenBlinkState;
        digitalWrite(GREEN_LED, greenBlinkState);
      }

      if (millis() - stateStartTime >= COOLDOWN_DURATION) {
        Serial.println("SYSTEM ARMED AGAIN");

        currentState = REARM_BEEP;

        beepCount = 0;
        buzzerState = false;
        blinkTimer = millis();
      }

      break;

    // ================= REARM =================
    case REARM_BEEP:

      digitalWrite(RED_LED, LOW);
      digitalWrite(GREEN_LED, HIGH);

      if (millis() - blinkTimer >= 200) {
        blinkTimer = millis();

        buzzerState = !buzzerState;
        digitalWrite(BUZZER_PIN, buzzerState);

        if (!buzzerState) beepCount++;

        if (beepCount >= 2) {
          digitalWrite(BUZZER_PIN, LOW);
          currentState = IDLE;
        }
      }

      break;
  }
}
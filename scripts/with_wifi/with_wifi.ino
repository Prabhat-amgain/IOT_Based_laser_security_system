#include <WiFi.h>
#include <ESP_Mail_Client.h>

// ---------------- WIFI ----------------
const char* ssid = "Aarus _DHFiberNet";
const char* password = "DHFibernet@0417019";

// ---------------- EMAIL ----------------
#define SMTP_HOST "smtp.gmail.com"
#define SMTP_PORT 465

const char* senderEmail = "louyak837@gmail.com";
const char* senderPassword = "uxww vkzy gakl uthv";
const char* recipientEmail = "sambegutd999@gmail.com";

SMTPSession smtp;

// ---------------- PINS ----------------
const int LDR_PIN = 34;
const int BUZZER_PIN = 18;
const int RED_LED = 19;
const int GREEN_LED = 21;
const int THRESHOLD = 2000;

// Timing — alarm/cooldown-sound durations stay exactly as original
const unsigned long ALARM_DURATION = 5000;
const unsigned long COOLDOWN_SOUND_DURATION = 3000;
const unsigned long COOLDOWN_DURATION_NORMAL = 3000;
const unsigned long COOLDOWN_DURATION_EXTENDED = 6000;
const unsigned long EMAIL_SLOW_THRESHOLD = 3000; // if email takes longer than this, extend cooldown

enum State { IDLE, ALARM, COOLDOWN_SOUND, COOLDOWN_WAIT, REARM_BEEP };
State currentState = IDLE;

unsigned long stateStartTime = 0;
unsigned long blinkTimer = 0;
bool greenBlinkState = false;

int beepCount = 0;
bool buzzerState = false;

volatile bool emailSent = false;
volatile bool emailInProgress = false;
volatile unsigned long emailStartTime = 0;
volatile unsigned long emailDuration = 0;

unsigned long currentCooldownDuration = COOLDOWN_DURATION_NORMAL; // decided when entering COOLDOWN_WAIT

bool isBeamBroken() {
  return analogRead(LDR_PIN) > THRESHOLD;
}

void setupTime() {
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  Serial.print("Waiting for time");

  time_t now = time(nullptr);
  unsigned long startWait = millis();
  while (now < 100000) {
    if (millis() - startWait > 10000) {
      Serial.println("\nNTP sync timed out, continuing anyway");
      return;
    }
    delay(500);
    Serial.print(".");
    now = time(nullptr);
  }
  Serial.println("\nTime synchronized!");
}

// ---------------- EMAIL TASK ----------------
void sendAlertEmailTask(void* parameter) {
  emailInProgress = true;
  emailStartTime = millis();

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected, skipping email");
    emailDuration = millis() - emailStartTime;
    emailInProgress = false;
    vTaskDelete(NULL);
    return;
  }

  ESP_Mail_Session session;
  session.server.host_name = SMTP_HOST;
  session.server.port = SMTP_PORT;
  session.login.email = senderEmail;
  session.login.password = senderPassword;
  session.login.user_domain = "";

  SMTP_Message message;
  message.sender.name = "ESP32 Security System";
  message.sender.email = senderEmail;
  message.subject = "Intrusion Alert!";
  message.addRecipient("User", recipientEmail);
  message.text.content = "Laser beam was broken - possible intrusion detected!";
  message.text.charSet = "utf-8";
  message.text.transfer_encoding = Content_Transfer_Encoding::enc_7bit;

  if (!smtp.connect(&session)) {
    Serial.println("SMTP connection failed");
  } else if (!MailClient.sendMail(&smtp, &message)) {
    Serial.println("Error sending Email: " + smtp.errorReason());
  } else {
    Serial.println("Alert email sent!");
  }

  smtp.closeSession();
  emailDuration = millis() - emailStartTime;
  Serial.println("Email task took " + String(emailDuration) + " ms");
  emailInProgress = false;
  vTaskDelete(NULL);
}

void triggerAlertEmail() {
  if (emailInProgress) return;

  xTaskCreatePinnedToCore(
    sendAlertEmailTask,
    "EmailTask",
    8192,
    NULL,
    1,
    NULL,
    0  // core 0 — core 1 keeps running the state machine untouched
  );
}

// ---------------- SETUP ----------------
void setup() {
  Serial.begin(115200);

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 15000) {
    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi Connected!");
    setupTime();
    smtp.debug(0);
  } else {
    Serial.println("\nWiFi connection failed, running without email alerts");
  }
}

// ---------------- LOOP ----------------
void loop() {

  switch (currentState) {

    // ================= IDLE ================= (unchanged)
    case IDLE:
      digitalWrite(RED_LED, LOW);
      digitalWrite(GREEN_LED, HIGH);
      digitalWrite(BUZZER_PIN, LOW);

      if (isBeamBroken()) {
        Serial.println("INTRUSION DETECTED!");
        currentState = ALARM;
        stateStartTime = millis();
        emailSent = false;
      }
      break;

    // ================= ALARM ================= (unchanged buzzer/LED behavior)
    case ALARM:
      digitalWrite(GREEN_LED, LOW);
      digitalWrite(RED_LED, HIGH);

      if (!emailSent) {
        triggerAlertEmail();
        emailSent = true;
      }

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

    // ================= COOLDOWN SOUND ================= (unchanged)
    case COOLDOWN_SOUND:
      digitalWrite(RED_LED, LOW);

      if (millis() - blinkTimer >= 300) {
        blinkTimer = millis();
        greenBlinkState = !greenBlinkState;
        digitalWrite(GREEN_LED, greenBlinkState);
      }

      digitalWrite(BUZZER_PIN, HIGH);

      if (millis() - stateStartTime >= COOLDOWN_SOUND_DURATION) {
        digitalWrite(BUZZER_PIN, LOW);

        // Decide cooldown length right here: still sending, or took longer than threshold → extend
        if (emailInProgress || emailDuration > EMAIL_SLOW_THRESHOLD) {
          currentCooldownDuration = COOLDOWN_DURATION_EXTENDED;
          Serial.println("Email slow/still sending — extending cooldown to 6s");
        } else {
          currentCooldownDuration = COOLDOWN_DURATION_NORMAL;
        }

        currentState = COOLDOWN_WAIT;
        stateStartTime = millis();
      }
      break;

    // ================= COOLDOWN WAIT ================= (duration now dynamic)
    case COOLDOWN_WAIT:
      digitalWrite(RED_LED, LOW);

      if (millis() - blinkTimer >= 300) {
        blinkTimer = millis();
        greenBlinkState = !greenBlinkState;
        digitalWrite(GREEN_LED, greenBlinkState);
      }

      if (millis() - stateStartTime >= currentCooldownDuration) {
        Serial.println("SYSTEM ARMED AGAIN");
        currentState = REARM_BEEP;
        beepCount = 0;
        buzzerState = false;
        blinkTimer = millis();
      }
      break;

    // ================= REARM ================= (unchanged)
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
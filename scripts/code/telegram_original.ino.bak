#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <ESP_Mail_Client.h>
#include <esp_task_wdt.h>
#include <HTTPClient.h>


// ---------------- WIFI ----------------
const char* ssid = "Aarus _DHFiberNet";
const char* password = "DHFibernet@0417019";

// ---------------- EMAIL ----------------
#define SMTP_HOST "smtp.gmail.com"
#define SMTP_PORT 465

const char* senderEmail = "louyak837@gmail.com";
const char* senderPassword = "uxww vkzy gakl uthv";
const char* recipientEmail = "louyak837@gmail.com";

SMTPSession smtp;

// ---------------- TELEGRAM ----------------
const char* botToken = "8811203682:AAGkzwxyS5Y1zzhWrd0bW8yC5T6Gw0oofcU";   // from BotFather
const char* chatID   = "6904715864";     // from getUpdates

// ---------------- PINS ----------------
const int LDR_PIN    = 34;
const int BUZZER_PIN = 18;
const int RED_LED    = 19;
const int GREEN_LED  = 21;
const int THRESHOLD  = 2000;

// Timing
const unsigned long ALARM_DURATION          = 5000;
const unsigned long COOLDOWN_SOUND_DURATION = 3000;
const unsigned long COOLDOWN_DURATION       = 6000;

enum State { IDLE, ALARM, COOLDOWN_SOUND, COOLDOWN_WAIT, REARM_BEEP };
State currentState = IDLE;

unsigned long stateStartTime = 0;
unsigned long blinkTimer     = 0;
bool greenBlinkState         = false;

int  beepCount   = 0;
bool buzzerState = false;

volatile bool alertSent       = false;
volatile bool alertInProgress = false;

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

// ---------------- EMAIL ----------------
void sendAlertEmail() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected, skipping email");
    return;
  }

  ESP_Mail_Session session;
  session.server.host_name  = SMTP_HOST;
  session.server.port       = SMTP_PORT;
  session.login.email       = senderEmail;
  session.login.password    = senderPassword;
  session.login.user_domain = "";

  SMTP_Message message;
  message.sender.name            = "ESP32 Security System";
  message.sender.email           = senderEmail;
  message.subject                = "Intrusion Alert!";
  message.addRecipient("User", recipientEmail);
  message.text.content           = "Laser beam was broken - possible intrusion detected!";
  message.text.charSet           = "utf-8";
  message.text.transfer_encoding = Content_Transfer_Encoding::enc_7bit;

  if (!smtp.connect(&session)) {
    Serial.println("SMTP connection failed");
    return;
  }
  if (!MailClient.sendMail(&smtp, &message)) {
    Serial.println("Error sending email: " + smtp.errorReason());
  } else {
    Serial.println("Alert email sent!");
  }
  smtp.closeSession();
}

// ---------------- TELEGRAM (direct HTTPClient) ----------------
void sendAlertTelegram() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected, skipping Telegram");
    return;
  }

  WiFiClientSecure client;
  client.setInsecure(); // skip cert validation

  HTTPClient http;
  String url = "https://api.telegram.org/bot" + String(botToken) + "/sendMessage";

  http.begin(client, url);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(10000); // 10s timeout

  String payload = "{\"chat_id\":\"" + String(chatID) +
                   "\",\"text\":\"Intrusion Alert!\\nLaser beam was broken - possible intrusion detected!\"}";

  int httpCode = http.POST(payload);

  if (httpCode == 200) {
    Serial.println("Telegram alert sent!");
  } else {
    Serial.println("Telegram send failed, HTTP code: " + String(httpCode));
    Serial.println("Response: " + http.getString()); // prints actual Telegram error
  }

  http.end();
}

// ---------------- ALERT TASK (core 0) ----------------
void sendAlertsTask(void* parameter) {
  alertInProgress = true;

  sendAlertEmail();
  sendAlertTelegram();

  Serial.println("Alert dispatch complete");
  alertInProgress = false;
  vTaskDelete(NULL);
}

void triggerAlerts() {
  if (alertInProgress) return;

  xTaskCreatePinnedToCore(
    sendAlertsTask,
    "AlertTask",
    16384,
    NULL,
    1,
    NULL,
    0
  );
}

// ---------------- SETUP ----------------
void setup() {
  Serial.begin(115200);

  esp_task_wdt_config_t wdt_config = {
    .timeout_ms    = 30000,
    .idle_core_mask = 0,
    .trigger_panic = false
  };
  esp_task_wdt_reconfigure(&wdt_config);

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RED_LED,    OUTPUT);
  pinMode(GREEN_LED,  OUTPUT);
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
    Serial.println("\nWiFi connection failed, running without alerts");
  }
}

// ---------------- LOOP ----------------
void loop() {

  switch (currentState) {

    case IDLE:
      digitalWrite(RED_LED,    LOW);
      digitalWrite(GREEN_LED,  HIGH);
      digitalWrite(BUZZER_PIN, LOW);

      if (isBeamBroken()) {
        Serial.println("INTRUSION DETECTED!");
        currentState   = ALARM;
        stateStartTime = millis();
        alertSent      = false;
      }
      break;

    case ALARM:
      digitalWrite(GREEN_LED, LOW);
      digitalWrite(RED_LED,   HIGH);

      if (!alertSent) {
        triggerAlerts();
        alertSent = true;
      }

      if ((millis() / 100) % 2 == 0)
        digitalWrite(BUZZER_PIN, HIGH);
      else
        digitalWrite(BUZZER_PIN, LOW);

      if (millis() - stateStartTime >= ALARM_DURATION) {
        digitalWrite(BUZZER_PIN, LOW);
        currentState   = COOLDOWN_SOUND;
        stateStartTime = millis();
      }
      break;

    case COOLDOWN_SOUND:
      digitalWrite(RED_LED, LOW);

      if (millis() - blinkTimer >= 300) {
        blinkTimer      = millis();
        greenBlinkState = !greenBlinkState;
        digitalWrite(GREEN_LED, greenBlinkState);
      }

      digitalWrite(BUZZER_PIN, HIGH);

      if (millis() - stateStartTime >= COOLDOWN_SOUND_DURATION) {
        digitalWrite(BUZZER_PIN, LOW);
        currentState   = COOLDOWN_WAIT;
        stateStartTime = millis();
      }
      break;

    case COOLDOWN_WAIT:
      digitalWrite(RED_LED, LOW);

      if (millis() - blinkTimer >= 300) {
        blinkTimer      = millis();
        greenBlinkState = !greenBlinkState;
        digitalWrite(GREEN_LED, greenBlinkState);
      }

      if (millis() - stateStartTime >= COOLDOWN_DURATION) {
        Serial.println("SYSTEM ARMED AGAIN");
        currentState = REARM_BEEP;
        beepCount    = 0;
        buzzerState  = false;
        blinkTimer   = millis();
      }
      break;

    case REARM_BEEP:
      digitalWrite(RED_LED,   LOW);
      digitalWrite(GREEN_LED, HIGH);

      if (millis() - blinkTimer >= 200) {
        blinkTimer  = millis();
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
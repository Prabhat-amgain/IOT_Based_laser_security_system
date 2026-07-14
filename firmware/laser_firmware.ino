// ============================================================================
// main_combined.ino — Laser Intrusion Alarm + Live Dashboard Bridge
// ============================================================================
// Your original alarm firmware (state machine, buzzer/LED pattern, Email +
// Telegram alerts) PLUS a bridge that reports over BOTH channels the
// Streamlit laser_guard dashboard understands:
//   - USB Serial lines containing "INTRUSION" / "PING"   (Wired mode)
//   - HTTP GET http://<host>:8000/intrusion?token=...    (Wireless mode)
//   - HTTP GET http://<host>:8000/ping?token=...
//
// You do NOT need to pick a mode on the firmware side — this sketch always
// reports on both. The dashboard sidebar radio button decides which channel
// it actually LISTENS to; the unused channel is simply ignored on that end.
//
// FILL IN before flashing:
//   - ssid / password        -> your WiFi network
//   - senderPassword         -> a Gmail App Password (not your login password)
//   - botToken / chatID      -> your real Telegram bot credentials
//   - twilioSID / twilioAuthToken / twilioFromNumber / twilioToNumber
//                             -> your real Twilio credentials (see twilio.com/console)
//   - GATEWAY_HOST            -> the IP shown in the dashboard's "Wireless
//                                Gateway Config" sidebar panel, e.g. 192.168.1.42
// ============================================================================

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <ESP_Mail_Client.h>
#include <esp_task_wdt.h>
#include <HTTPClient.h>
#include <base64.h>

// ---------------- WIFI ----------------
const char* ssid     = "YOUR_WIFI_SSID";
const char* password = "YOUR_WIFI_PASSWORD";

// ---------------- EMAIL ----------------
#define SMTP_HOST "smtp.gmail.com"
#define SMTP_PORT 465

const char* senderEmail    = "yourmail@gmail.com";
const char* senderPassword = "YOUR_GMAIL_APP_PASSWORD";
const char* recipientEmail = "yourmail@gmail.com";

SMTPSession smtp;

// ---------------- TELEGRAM ----------------
const char* botToken = "YOUR_TELEGRAM_BOT_TOKEN";
const char* chatID   = "YOUR_TELEGRAM_CHAT_ID";

// ---------------- TWILIO (SMS) ----------------
// From console.twilio.com: Account SID + Auth Token on the dashboard home page.
// twilioFromNumber is the Twilio number you were assigned/bought.
// twilioToNumber is your real phone. Both MUST be in E.164 format, e.g. +15551234567.
// Trial accounts: the "to" number must be verified in the Twilio console first,
// and outgoing texts will be prefixed with "Sent from your Twilio trial account".
const char* twilioSID         = "YOUR_TWILIO_ACCOUNT_SID";
const char* twilioAuthToken   = "YOUR_TWILIO_AUTH_TOKEN";
const char* twilioFromNumber  = "+1XXXXXXXXXX";
const char* twilioToNumber    = "+1XXXXXXXXXX";

// ---------------- STREAMLIT DASHBOARD GATEWAY ----------------
// Matches config.py: HTTP_GATEWAY_PORT = 8000, WEBHOOK_SECRET = "laserguard2024"
const char* GATEWAY_HOST  = "192.168.1.42";   // <-- set to the IP the sidebar shows
const int   GATEWAY_PORT  = 8000;
const char* WEBHOOK_TOKEN = "laserguard2024";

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
const unsigned long DASHBOARD_PING_INTERVAL = 5000;   // heartbeat cadence

enum State { IDLE, ALARM, COOLDOWN_SOUND, COOLDOWN_WAIT, REARM_BEEP };
State currentState = IDLE;

unsigned long stateStartTime    = 0;
unsigned long blinkTimer        = 0;
unsigned long lastDashboardPing = 0;
bool greenBlinkState            = false;

int  beepCount   = 0;
bool buzzerState = false;

volatile bool alertSent       = false;
volatile bool alertInProgress = false;
volatile bool pingInProgress  = false;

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

// ---------------- TELEGRAM ----------------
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
  http.setTimeout(10000);

  String payload = "{\"chat_id\":\"" + String(chatID) +
                   "\",\"text\":\"Intrusion Alert!\\nLaser beam was broken - possible intrusion detected!\"}";

  int httpCode = http.POST(payload);

  if (httpCode == 200) {
    Serial.println("Telegram alert sent!");
  } else {
    Serial.println("Telegram send failed, HTTP code: " + String(httpCode));
    Serial.println("Response: " + http.getString());
  }

  http.end();
}

// ---------------- TWILIO (SMS) ----------------
// Twilio's API is a plain HTTPS form POST — no SDK needed. Auth is HTTP Basic
// (Account SID as username, Auth Token as password), which HTTPClient can
// build for us via setAuthorization().
String urlEncode(const String &str) {
  String encoded = "";
  for (unsigned int i = 0; i < str.length(); i++) {
    char c = str.charAt(i);
    if (isalnum(c)) {
      encoded += c;
    } else if (c == ' ') {
      encoded += '+';
    } else {
      char hi = (c >> 4) & 0xf;
      char lo = c & 0xf;
      encoded += '%';
      encoded += (hi > 9) ? (hi - 10 + 'A') : (hi + '0');
      encoded += (lo > 9) ? (lo - 10 + 'A') : (lo + '0');
    }
  }
  return encoded;
}

void sendAlertSMS() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected, skipping SMS");
    return;
  }

  WiFiClientSecure client;
  client.setInsecure(); // skip cert validation, same approach as Telegram above

  HTTPClient http;
  String url = "https://api.twilio.com/2010-04-01/Accounts/" + String(twilioSID) + "/Messages.json";

  http.begin(client, url);
  http.setAuthorization(twilioSID, twilioAuthToken);   // HTTP Basic auth
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  http.setTimeout(10000);

  String body = "To=" + urlEncode(twilioToNumber) +
                "&From=" + urlEncode(twilioFromNumber) +
                "&Body=" + urlEncode("Intrusion Alert! Laser beam was broken - possible intrusion detected!");

  int httpCode = http.POST(body);

  if (httpCode == 200 || httpCode == 201) {
    Serial.println("Twilio SMS sent!");
  } else {
    Serial.println("Twilio send failed, HTTP code: " + String(httpCode));
    Serial.println("Response: " + http.getString());
  }

  http.end();
}

// ---------------- DASHBOARD BRIDGE ----------------
// Plain HTTP (not HTTPS) — matches communication/http_gateway.py, which runs
// a local ThreadingHTTPServer with no TLS.
bool sendDashboardWebhook(const char* route) {
  if (WiFi.status() != WL_CONNECTED) return false;

  HTTPClient http;
  String url = "http://" + String(GATEWAY_HOST) + ":" + String(GATEWAY_PORT)
               + route + "?token=" + WEBHOOK_TOKEN;
  http.begin(url);
  http.setTimeout(3000);
  int code = http.GET();
  http.end();
  return code == 200;
}

// ---------------- ALERT TASK (core 0) ----------------
void sendAlertsTask(void* parameter) {
  alertInProgress = true;

  sendAlertEmail();
  sendAlertTelegram();
  sendAlertSMS();
  sendDashboardWebhook("/intrusion");   // wireless-mode dashboard notification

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

// ---------------- DASHBOARD HEARTBEAT TASK (core 0) ----------------
void sendPingTask(void* parameter) {
  pingInProgress = true;
  sendDashboardWebhook("/ping");
  pingInProgress = false;
  vTaskDelete(NULL);
}

void sendDashboardHeartbeat() {
  // Always tell the Wired listener we're alive (non-blocking)
  Serial.println("PING");

  // Fire the Wireless heartbeat in the background so it never blocks the
  // buzzer/LED timing in the main loop
  if (!pingInProgress) {
    xTaskCreatePinnedToCore(
      sendPingTask,
      "PingTask",
      8192,
      NULL,
      1,
      NULL,
      0
    );
  }
}

// ---------------- SETUP ----------------
void setup() {
  Serial.begin(115200);   // must match the dashboard's Serial Baud Rate selector

  esp_task_wdt_config_t wdt_config = {
    .timeout_ms     = 30000,
    .idle_core_mask = 0,
    .trigger_panic  = false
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
    Serial.println("\nWiFi connection failed, running without WiFi-based alerts");
    Serial.println("(Serial/Wired dashboard mode will still work.)");
  }
}

// ---------------- LOOP ----------------
void loop() {

  // Dashboard heartbeat — runs regardless of alarm state, every 5s
  if (millis() - lastDashboardPing >= DASHBOARD_PING_INTERVAL) {
    sendDashboardHeartbeat();
    lastDashboardPing = millis();
  }

  switch (currentState) {

    case IDLE:
      digitalWrite(RED_LED,    LOW);
      digitalWrite(GREEN_LED,  HIGH);
      digitalWrite(BUZZER_PIN, LOW);

      if (isBeamBroken()) {
        Serial.println("INTRUSION DETECTED!");   // Wired dashboard mode picks this up
        currentState   = ALARM;
        stateStartTime = millis();
        alertSent      = false;
      }
      break;

    case ALARM:
      digitalWrite(GREEN_LED, LOW);
      digitalWrite(RED_LED,   HIGH);

      if (!alertSent) {
        triggerAlerts();   // Email + Telegram + dashboard /intrusion webhook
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

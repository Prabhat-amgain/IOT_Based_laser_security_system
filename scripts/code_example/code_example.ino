/* ============================================================================
   LASER PERIMETER — ESP32 Intruder Detection Node
   ----------------------------------------------------------------------------
   Sensor  : LDR / laser receiver on GPIO34 (beam broken when reading > threshold)
   Outputs : Buzzer, red LED (alarm), green LED (armed)
   Alerts  : Gmail SMTP  +  Telegram  +  Twilio SMS
   UI      : Built-in web console at http://<device-ip>/  (or http://laser.local)
   ============================================================================ */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <ESP_Mail_Client.h>
#include <esp_task_wdt.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <time.h>

// ---------------- WIFI ----------------
const char* ssid     = " WIFI Namw";
const char* password = "WIFI PASSWORD";

const char* MDNS_NAME = "laser";          // -> http://laser.local

// ---------------- TIME ----------------
const long GMT_OFFSET_SEC      = 20700;   // +05:45 Nepal. Change for your zone.
const int  DAYLIGHT_OFFSET_SEC = 0;

// ---------------- EMAIL ----------------
#define SMTP_HOST "smtp.gmail.com"
#define SMTP_PORT 465

const char* senderEmail    = " sending email";
const char* senderPassword = "app password of gmail form sender";
const char* recipientEmail = "receiving email";

SMTPSession smtp;

// ---------------- TELEGRAM ----------------
const char* botToken = "telegram bot token";
const char* chatID   = "chai id";

// ---------------- TWILIO ----------------
// console.twilio.com -> Account Info. Trial accounts can only text VERIFIED numbers.
// For WhatsApp instead of SMS use: "whatsapp:+14155238886" / "whatsapp:+9779800000000"
const char* TWILIO_ACCOUNT_SID = "";
const char* TWILIO_AUTH_TOKEN  = "";
const char* TWILIO_FROM_NUMBER = "";   // your Twilio number
const char* TWILIO_TO_NUMBER   = ""; // where the SMS goes

// Trial accounts reject any custom Body text (error 572006) - the Body must be
// exactly one of Twilio's fixed template keywords instead of real message text:
// sms_2fa, sms_appointment_reminders, sms_order_confirmation, sms_delivery_updates,
// sms_customer_support, sms_marketing_promotions, sms_event_notifications,
// sms_account_alerts, sms_feedback_surveys, sms_internal_alerts.
// Once the account is upgraded (billing added), switch TWILIO_TRIAL_MODE to false
// to send the real alert text instead.
const bool  TWILIO_TRIAL_MODE     = true;
const char* TWILIO_TEMPLATE_BODY  = "sms_account_alerts";

// ---------------- PINS ----------------
const int LDR_PIN    = 34;
const int BUZZER_PIN = 18;
const int RED_LED    = 19;
const int GREEN_LED  = 21;

const int DEFAULT_THRESHOLD = 2000;

// Timing
const unsigned long ALARM_DURATION          = 5000;
const unsigned long COOLDOWN_SOUND_DURATION = 3000;
const unsigned long COOLDOWN_DURATION       = 6000;

// ---------------- STATE ----------------
enum State { DISARMED, IDLE, ALARM, COOLDOWN_SOUND, COOLDOWN_WAIT, REARM_BEEP };
State currentState = IDLE;

unsigned long stateStartTime = 0;
unsigned long blinkTimer     = 0;
bool greenBlinkState         = false;

int  beepCount   = 0;
bool buzzerState = false;

volatile bool alertSent       = false;
volatile bool alertInProgress = false;

// Runtime config (persisted to NVS)
int  threshold      = DEFAULT_THRESHOLD;
bool channelEmail   = true;
bool channelTelegram= true;
bool channelTwilio  = false;
bool wantArmed      = true;

// Live sensor
volatile int sensorValue = 0;
const int HIST_LEN = 60;
uint16_t sensorHist[HIST_LEN];
int      histIdx = 0;
unsigned long lastSample = 0, lastHist = 0;

// Stats
unsigned long intrusionCount = 0;
unsigned long sentEmail = 0, sentTelegram = 0, sentTwilio = 0;
String lastIntrusionAt = "--";

// Alert dispatch request
#define CH_EMAIL    0x01
#define CH_TELEGRAM 0x02
#define CH_TWILIO   0x04
volatile uint8_t pendingMask = 0;
volatile bool    pendingTest = false;

Preferences prefs;
WebServer server(80);

// ============================ EVENT LOG ====================================
#define LOG_SIZE 24
struct LogEntry { char ts[9]; char msg[72]; uint8_t level; };
LogEntry eventLog[LOG_SIZE];
int logHead = 0, logCount = 0;
portMUX_TYPE logMux = portMUX_INITIALIZER_UNLOCKED;

String clockString() {
  time_t now = time(nullptr);
  if (now < 100000) return String("--:--:--");
  struct tm t;
  localtime_r(&now, &t);
  char buf[9];
  strftime(buf, sizeof(buf), "%H:%M:%S", &t);
  return String(buf);
}

String stampString() {
  time_t now = time(nullptr);
  if (now < 100000) return String("time not synced");
  struct tm t;
  localtime_r(&now, &t);
  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
  return String(buf);
}

// level: 0 info, 1 ok, 2 warn, 3 alert
void logEvent(uint8_t level, const String& msg) {
  String ts = clockString();
  portENTER_CRITICAL(&logMux);
  LogEntry* e = &eventLog[logHead];
  strncpy(e->ts, ts.c_str(), sizeof(e->ts) - 1);  e->ts[sizeof(e->ts) - 1]  = 0;
  strncpy(e->msg, msg.c_str(), sizeof(e->msg) - 1); e->msg[sizeof(e->msg) - 1] = 0;
  e->level = level;
  logHead = (logHead + 1) % LOG_SIZE;
  if (logCount < LOG_SIZE) logCount++;
  portEXIT_CRITICAL(&logMux);

  Serial.println("[" + ts + "] " + msg);
}

// ============================ HELPERS ======================================
String urlEncode(const String& s) {
  String out;
  char buf[5];
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += c;
    } else if (c == ' ') {
      out += '+';
    } else {
      sprintf(buf, "%%%02X", (unsigned char)c);
      out += buf;
    }
  }
  return out;
}

String jsonEsc(const char* s) {
  String out;
  for (const char* p = s; *p; p++) {
    if (*p == '"' || *p == '\\') { out += '\\'; out += *p; }
    else if (*p == '\n')          { out += "\\n"; }
    else if ((unsigned char)*p < 0x20) { /* drop */ }
    else out += *p;
  }
  return out;
}

bool isBeamBroken() { return sensorValue > threshold; }

const char* stateName() {
  switch (currentState) {
    case DISARMED:       return "DISARMED";
    case IDLE:           return "ARMED";
    case ALARM:          return "INTRUSION";
    case COOLDOWN_SOUND: return "COOLDOWN";
    case COOLDOWN_WAIT:  return "COOLDOWN";
    case REARM_BEEP:     return "REARMING";
  }
  return "UNKNOWN";
}

void saveConfig() {
  prefs.begin("laser", false);
  prefs.putInt("thr", threshold);
  prefs.putBool("email", channelEmail);
  prefs.putBool("tg", channelTelegram);
  prefs.putBool("tw", channelTwilio);
  prefs.putBool("armed", wantArmed);
  prefs.end();
}

void loadConfig() {
  prefs.begin("laser", true);
  threshold       = prefs.getInt("thr", DEFAULT_THRESHOLD);
  channelEmail    = prefs.getBool("email", true);
  channelTelegram = prefs.getBool("tg", true);
  channelTwilio   = prefs.getBool("tw", false);
  wantArmed       = prefs.getBool("armed", true);
  prefs.end();
}

void setupTime() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, "pool.ntp.org", "time.nist.gov");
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

// ============================ ALERT CHANNELS ===============================
bool sendAlertEmail(const String& body, bool isTest) {
  if (WiFi.status() != WL_CONNECTED) { logEvent(2, "Email skipped - no WiFi"); return false; }

  ESP_Mail_Session session;
  session.server.host_name  = SMTP_HOST;
  session.server.port       = SMTP_PORT;
  session.login.email       = senderEmail;
  session.login.password    = senderPassword;
  session.login.user_domain = "";

  SMTP_Message message;
  message.sender.name            = "ESP32 Security System";
  message.sender.email           = senderEmail;
  message.subject                = isTest ? "Laser Perimeter - Test Alert"
                                          : "Intrusion Alert!";
  message.addRecipient("User", recipientEmail);
  message.text.content           = body.c_str();
  message.text.charSet           = "utf-8";
  message.text.transfer_encoding = Content_Transfer_Encoding::enc_7bit;

  if (!smtp.connect(&session)) { logEvent(2, "SMTP connection failed"); return false; }

  bool ok = MailClient.sendMail(&smtp, &message);
  if (!ok) logEvent(2, "Email failed: " + smtp.errorReason());
  else     { sentEmail++; logEvent(1, isTest ? "Test email sent" : "Alert email sent"); }

  smtp.closeSession();
  return ok;
}

bool sendAlertTelegram(const String& body) {
  if (WiFi.status() != WL_CONNECTED) { logEvent(2, "Telegram skipped - no WiFi"); return false; }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  String url = "https://api.telegram.org/bot" + String(botToken) + "/sendMessage";
  if (!http.begin(client, url)) { logEvent(2, "Telegram begin() failed"); return false; }
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(10000);

  String payload = "{\"chat_id\":\"" + String(chatID) +
                   "\",\"text\":\"" + jsonEsc(body.c_str()) + "\"}";

  int httpCode = http.POST(payload);
  bool ok = (httpCode == 200);
  if (ok) { sentTelegram++; logEvent(1, "Telegram alert sent"); }
  else    { logEvent(2, "Telegram failed, HTTP " + String(httpCode));
            Serial.println("Response: " + http.getString()); }

  http.end();
  return ok;
}

bool sendAlertTwilio(const String& body) {
  if (WiFi.status() != WL_CONNECTED) { logEvent(2, "Twilio skipped - no WiFi"); return false; }
  if (strncmp(TWILIO_ACCOUNT_SID, "AC", 2) != 0 || strlen(TWILIO_ACCOUNT_SID) < 30) {
    logEvent(2, "Twilio not configured - fill in SID/token");
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  String url = "https://api.twilio.com/2010-04-01/Accounts/" +
               String(TWILIO_ACCOUNT_SID) + "/Messages.json";
  if (!http.begin(client, url)) { logEvent(2, "Twilio begin() failed"); return false; }

  // Must come after begin() - sends "Authorization: Basic base64(SID:TOKEN)"
  http.setAuthorization(TWILIO_ACCOUNT_SID, TWILIO_AUTH_TOKEN);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  http.setTimeout(12000);

  String post = "To="   + urlEncode(TWILIO_TO_NUMBER) +
                "&From=" + urlEncode(TWILIO_FROM_NUMBER) +
                "&Body=" + urlEncode(TWILIO_TRIAL_MODE ? String(TWILIO_TEMPLATE_BODY) : body);

  int httpCode = http.POST(post);
  bool ok = (httpCode == 200 || httpCode == 201);   // Twilio returns 201 Created
  if (ok) { sentTwilio++; logEvent(1, "Twilio SMS sent"); }
  else    { logEvent(2, "Twilio failed, HTTP " + String(httpCode));
            Serial.println("Response: " + http.getString()); }

  http.end();
  return ok;
}

// ---------------- ALERT TASK (core 0) ----------------
void sendAlertsTask(void* parameter) {
  alertInProgress = true;

  uint8_t mask = pendingMask;
  bool    test = pendingTest;

  String when = stampString();
  String body = test
    ? "Laser Perimeter TEST\nAll systems nominal. No intrusion.\nTime: " + when
    : "INTRUSION ALERT\nLaser beam was broken - possible intrusion detected!\nTime: " + when +
      "\nSensor: " + String(sensorValue) + " / threshold " + String(threshold);

  if (mask & CH_EMAIL)    sendAlertEmail(body, test);
  if (mask & CH_TELEGRAM) sendAlertTelegram(body);
  if (mask & CH_TWILIO)   sendAlertTwilio(body);

  logEvent(0, "Alert dispatch complete");
  alertInProgress = false;
  vTaskDelete(NULL);
}

void dispatchAlerts(uint8_t mask, bool isTest) {
  if (alertInProgress) { logEvent(0, "Dispatch busy - request ignored"); return; }
  if (mask == 0)       { logEvent(0, "No channels enabled");            return; }

  pendingMask = mask;
  pendingTest = isTest;

  xTaskCreatePinnedToCore(sendAlertsTask, "AlertTask", 16384, NULL, 1, NULL, 0);
}

uint8_t enabledChannelMask() {
  uint8_t m = 0;
  if (channelEmail)    m |= CH_EMAIL;
  if (channelTelegram) m |= CH_TELEGRAM;
  if (channelTwilio)   m |= CH_TWILIO;
  return m;
}

// ============================ WEB CONSOLE UI ===============================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#ffffff">
<title>Laser Perimeter — Security Console</title>
<style>
*,*::before,*::after{box-sizing:border-box;margin:0;padding:0}
html{color-scheme:light;-webkit-text-size-adjust:100%}

:root{
  --bg:#f4f6f9; --surface:#fff; --surface2:#f8fafc;
  --line:#e4e9ef; --line2:#f0f3f7;
  --txt:#101828; --txt2:#5a6779; --txt3:#8d97a6;
  --ok:#059669; --warn:#d97706; --bad:#dc2626; --slate:#64748b;
  --accent:#059669; --wash:rgba(5,150,105,.07); --ring:rgba(5,150,105,.20);
  --sh:0 1px 2px rgba(16,24,40,.04), 0 4px 14px rgba(16,24,40,.05);
  --r:14px;
}
body[data-state="INTRUSION"]{--accent:#dc2626;--wash:rgba(220,38,38,.08);--ring:rgba(220,38,38,.20)}
body[data-state="COOLDOWN"],body[data-state="REARMING"]{--accent:#d97706;--wash:rgba(217,119,6,.08);--ring:rgba(217,119,6,.20)}
body[data-state="DISARMED"]{--accent:#64748b;--wash:rgba(100,116,139,.07);--ring:rgba(100,116,139,.18)}

body{
  background:var(--bg); color:var(--txt); min-height:100vh; padding-bottom:48px;
  font:15px/1.55 system-ui,-apple-system,"Segoe UI",Roboto,Helvetica,Arial,sans-serif;
  -webkit-font-smoothing:antialiased;
}
.mono{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-variant-numeric:tabular-nums}
.wrap{max-width:1120px;margin:0 auto;padding:0 clamp(14px,3.2vw,28px)}
:focus-visible{outline:2px solid var(--accent);outline-offset:2px;border-radius:6px}

/* ---------- header ---------- */
header{position:sticky;top:0;z-index:30;background:rgba(255,255,255,.86);
  backdrop-filter:saturate(180%) blur(12px);-webkit-backdrop-filter:saturate(180%) blur(12px);
  border-bottom:1px solid var(--line);margin-bottom:20px}
.hrow{max-width:1120px;margin:0 auto;padding:12px clamp(14px,3.2vw,28px);
  display:flex;align-items:center;justify-content:space-between;gap:12px}
.brand{display:flex;align-items:center;gap:11px;min-width:0}
.mark{width:36px;height:36px;border-radius:10px;flex:none;position:relative;
  background:linear-gradient(145deg,var(--accent),rgba(0,0,0,.18));
  box-shadow:0 0 0 3px var(--wash);transition:background .4s}
.mark::after{content:"";position:absolute;inset:0;margin:auto;width:15px;height:2px;
  border-radius:2px;background:#fff;opacity:.95}
.brand h1{font-size:14.5px;font-weight:650;letter-spacing:-.01em;white-space:nowrap}
.brand p{font-size:11px;color:var(--txt3);letter-spacing:.09em;text-transform:uppercase;font-weight:500}
.link{display:inline-flex;align-items:center;gap:7px;font-size:12.5px;font-weight:550;color:var(--txt2);
  background:var(--surface);border:1px solid var(--line);padding:6px 12px;border-radius:999px;
  box-shadow:var(--sh);white-space:nowrap}
.dot{width:7px;height:7px;border-radius:50%;background:var(--txt3);flex:none}
.link.on{color:var(--ok);border-color:rgba(5,150,105,.28)}
.link.on .dot{background:var(--ok);animation:pulse 2s ease-in-out infinite}
.link.off{color:var(--bad);border-color:rgba(220,38,38,.28)}
.link.off .dot{background:var(--bad)}
@keyframes pulse{50%{opacity:.3}}

/* ---------- surfaces ---------- */
.card{background:var(--surface);border:1px solid var(--line);border-radius:var(--r);box-shadow:var(--sh)}
.main{display:grid;gap:16px;grid-template-columns:1fr}
@media(min-width:920px){.main{grid-template-columns:1.45fr 1fr;align-items:start}}
.col{display:grid;gap:16px;min-width:0;align-content:start}

/* ---------- hero ---------- */
.hero{padding:clamp(18px,3vw,26px);margin-bottom:16px;display:flex;gap:20px;
  align-items:center;justify-content:space-between;flex-wrap:wrap;position:relative;overflow:hidden;
  background:linear-gradient(160deg,var(--wash),rgba(255,255,255,0) 55%),var(--surface)}
.hero::before{content:"";position:absolute;left:0;top:0;bottom:0;width:4px;background:var(--accent);transition:background .4s}
.badge{display:inline-flex;align-items:center;gap:6px;font-size:11px;font-weight:650;letter-spacing:.1em;
  text-transform:uppercase;color:var(--accent);background:var(--wash);
  border:1px solid var(--ring);padding:4px 10px;border-radius:999px}
.badge i{width:6px;height:6px;border-radius:50%;background:var(--accent);animation:pulse 1.8s ease-in-out infinite}
.hero h2{font-size:clamp(24px,4.6vw,32px);font-weight:670;letter-spacing:-.025em;margin:11px 0 5px;line-height:1.15}
.hero p{color:var(--txt2);font-size:14px;max-width:46ch}
.acts{display:flex;gap:8px;flex-wrap:wrap}
@media(max-width:600px){.acts{width:100%}.acts .btn{flex:1 1 120px}}

/* ---------- buttons ---------- */
.btn{font:inherit;font-size:14px;font-weight:570;cursor:pointer;border-radius:9px;
  min-height:42px;padding:0 18px;border:1px solid var(--line);background:var(--surface);
  color:var(--txt);transition:.15s ease;white-space:nowrap;box-shadow:0 1px 2px rgba(16,24,40,.04)}
.btn:hover:not(:disabled){background:var(--surface2);border-color:#d3dae3}
.btn:active:not(:disabled){transform:translateY(1px)}
.btn.primary{background:var(--accent);border-color:var(--accent);color:#fff;
  box-shadow:0 1px 2px rgba(16,24,40,.10),0 0 0 3px var(--wash)}
.btn.primary:hover:not(:disabled){filter:brightness(1.07);background:var(--accent)}
.btn.danger{color:var(--bad);border-color:rgba(220,38,38,.28)}
.btn.danger:hover:not(:disabled){background:rgba(220,38,38,.05)}
.btn.sm{min-height:32px;padding:0 13px;font-size:12.5px;border-radius:8px}
.btn:disabled{opacity:.45;cursor:not-allowed}

/* ---------- stat tiles ---------- */
.tiles{display:grid;grid-template-columns:repeat(2,1fr);gap:12px;margin-bottom:16px}
@media(min-width:680px){.tiles{grid-template-columns:repeat(4,1fr)}}
.tile{padding:15px 17px}
.tile span{display:block;font-size:10.5px;font-weight:600;letter-spacing:.1em;
  text-transform:uppercase;color:var(--txt3);margin-bottom:6px}
.tile b{font-size:clamp(21px,3.4vw,26px);font-weight:640;letter-spacing:-.02em;display:block}
.tile small{display:block;font-size:11.5px;font-weight:450;color:var(--txt3);margin-top:2px}

/* ---------- panels ---------- */
.panel{padding:clamp(16px,2.4vw,21px)}
.phead{display:flex;align-items:center;justify-content:space-between;gap:10px;margin-bottom:15px}
.phead h3{font-size:11.5px;font-weight:650;letter-spacing:.1em;text-transform:uppercase;color:var(--txt3)}
.phead em{font-style:normal;font-size:12px;font-weight:560;color:var(--txt3)}

/* ---------- gauge + chart ---------- */
.gauge{height:10px;border-radius:99px;background:var(--line2);position:relative;overflow:hidden;margin:2px 0 9px}
.gauge b{position:absolute;inset:0 auto 0 0;width:0;border-radius:99px;
  background:var(--accent);transition:width .3s ease,background .4s}
.gauge u{position:absolute;top:-2px;bottom:-2px;width:2px;border-radius:2px;
  background:var(--bad);opacity:.7;transition:left .25s}
.glab{display:flex;justify-content:space-between;font-size:11.5px;color:var(--txt3);font-weight:500}
canvas{width:100%;height:104px;display:block;margin-top:14px}
@media(min-width:920px){canvas{height:126px}}

/* ---------- channels ---------- */
.ch{display:flex;align-items:center;gap:12px;padding:13px 0;border-top:1px solid var(--line2)}
.ch:first-of-type{border-top:0;padding-top:2px}
.ch-i{width:34px;height:34px;border-radius:9px;flex:none;display:grid;place-items:center;
  font-size:15px;background:var(--surface2);border:1px solid var(--line);color:var(--txt2)}
.ch-m{flex:1;min-width:0}
.ch-m b{display:block;font-size:14px;font-weight:580}
.ch-m span{display:block;font-size:11.5px;color:var(--txt3);overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.sw{position:relative;width:42px;height:25px;border-radius:99px;background:#dfe4ea;
  border:none;cursor:pointer;transition:background .2s;flex:none;padding:0}
.sw::after{content:"";position:absolute;top:3px;left:3px;width:19px;height:19px;border-radius:50%;
  background:#fff;box-shadow:0 1px 3px rgba(16,24,40,.25);transition:transform .2s}
.sw.on{background:var(--ok)}
.sw.on::after{transform:translateX(17px)}

/* ---------- config rows ---------- */
.row{display:flex;align-items:center;justify-content:space-between;gap:12px;
  padding:12px 0;border-top:1px solid var(--line2);font-size:14px}
.row:first-of-type{border-top:0;padding-top:2px}
.row label{color:var(--txt2)}
.row b{font-weight:560}
.slide{display:block;padding:2px 0 12px;border-bottom:1px solid var(--line2);margin-bottom:2px}
.slide-h{display:flex;justify-content:space-between;align-items:center;font-size:14px}
.slide-h label{color:var(--txt2)}
input[type=range]{-webkit-appearance:none;appearance:none;width:100%;height:5px;border-radius:99px;
  background:var(--line2);outline:none;margin:14px 0 7px;cursor:pointer}
input[type=range]::-webkit-slider-thumb{-webkit-appearance:none;width:20px;height:20px;border-radius:50%;
  background:#fff;border:1px solid #d3dae3;box-shadow:0 1px 4px rgba(16,24,40,.22);cursor:pointer}
input[type=range]::-moz-range-thumb{width:20px;height:20px;border-radius:50%;background:#fff;
  border:1px solid #d3dae3;box-shadow:0 1px 4px rgba(16,24,40,.22);cursor:pointer}

/* ---------- log ---------- */
.log{max-height:268px;overflow-y:auto;margin:0 -6px;padding:0 2px}
@media(min-width:920px){.log{max-height:330px}}
.lrow{display:flex;gap:10px;align-items:baseline;padding:8px 6px;border-radius:8px;font-size:13.5px}
.lrow:hover{background:var(--surface2)}
.lrow time{color:var(--txt3);font-size:11.5px;flex:none;
  font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-variant-numeric:tabular-nums}
.lrow i{width:6px;height:6px;border-radius:50%;flex:none;background:#cbd3dd;transform:translateY(-1px)}
.lrow span{min-width:0;word-break:break-word;color:var(--txt2)}
.l1 i{background:var(--ok)} .l2 i{background:var(--warn)} .l3 i{background:var(--bad)}
.l3 span{color:var(--bad);font-weight:540}
.empty{color:var(--txt3);font-size:13.5px;text-align:center;padding:30px 0}

footer{text-align:center;color:var(--txt3);font-size:11.5px;margin-top:26px;letter-spacing:.03em}

/* ---------- toast ---------- */
#toast{position:fixed;left:50%;bottom:24px;z-index:60;transform:translate(-50%,120px);
  background:var(--txt);color:#fff;font-size:13.5px;font-weight:520;padding:12px 20px;
  border-radius:11px;box-shadow:0 12px 32px rgba(16,24,40,.26);
  transition:transform .32s cubic-bezier(.18,.9,.28,1.25);max-width:calc(100vw - 32px);text-align:center}
#toast.show{transform:translate(-50%,0)}
</style></head>

<body data-state="">
<header>
  <div class="hrow">
    <div class="brand">
      <div class="mark"></div>
      <div><h1>Laser Perimeter</h1><p>ESP32 Security Node</p></div>
    </div>
    <div class="link" id="link"><span class="dot"></span><span id="linkTxt">connecting</span></div>
  </div>
</header>

<div class="wrap">

  <section class="card hero">
    <div>
      <span class="badge"><i></i><span id="badge">standby</span></span>
      <h2 id="stateTitle">Connecting</h2>
      <p id="stateDesc">Waiting for the node to respond&hellip;</p>
    </div>
    <div class="acts">
      <button class="btn primary" id="armBtn">Arm</button>
      <button class="btn" id="silenceBtn">Silence</button>
      <button class="btn" id="testBtn">Test alert</button>
    </div>
  </section>

  <div class="tiles">
    <div class="card tile"><span>Sensor</span><b class="mono" id="tSensor">&mdash;</b></div>
    <div class="card tile"><span>Threshold</span><b class="mono" id="tThr">&mdash;</b></div>
    <div class="card tile"><span>Intrusions</span><b class="mono" id="tIntr">&mdash;</b><small id="tLast"></small></div>
    <div class="card tile"><span>Uptime</span><b class="mono" id="tUp">&mdash;</b></div>
  </div>

  <div class="main">
    <div class="col">
      <section class="card panel">
        <div class="phead"><h3>Beam monitor</h3><em id="beamTxt">&mdash;</em></div>
        <div class="gauge"><b id="gFill"></b><u id="gMark"></u></div>
        <div class="glab"><span>0</span><span class="mono" id="gVal">&mdash;</span><span>4095</span></div>
        <canvas id="chart"></canvas>
      </section>

      <section class="card panel">
        <div class="phead"><h3>Event log</h3><em id="logCount"></em></div>
        <div class="log" id="log"><div class="empty">No events yet</div></div>
      </section>
    </div>

    <div class="col">
      <section class="card panel">
        <div class="phead"><h3>Alert channels</h3></div>

        <div class="ch">
          <div class="ch-i">&#9993;</div>
          <div class="ch-m"><b>Email</b><span id="cEmail">SMTP</span></div>
          <button class="btn sm" data-test="email">Test</button>
          <button class="sw" data-ch="email" role="switch" aria-label="Toggle email alerts"></button>
        </div>
        <div class="ch">
          <div class="ch-i">&#9992;</div>
          <div class="ch-m"><b>Telegram</b><span id="cTg">Bot API</span></div>
          <button class="btn sm" data-test="telegram">Test</button>
          <button class="sw" data-ch="telegram" role="switch" aria-label="Toggle Telegram alerts"></button>
        </div>
        <div class="ch">
          <div class="ch-i">&#9990;</div>
          <div class="ch-m"><b>Twilio SMS</b><span id="cTw">REST API</span></div>
          <button class="btn sm" data-test="twilio">Test</button>
          <button class="sw" data-ch="twilio" role="switch" aria-label="Toggle Twilio alerts"></button>
        </div>
      </section>

      <section class="card panel">
        <div class="phead"><h3>Configuration</h3></div>
        <div class="slide">
          <div class="slide-h"><label for="thr">Trigger threshold</label><b class="mono" id="thrVal">&mdash;</b></div>
          <input type="range" id="thr" min="100" max="4000" step="25" value="2000">
          <div class="glab"><span>more sensitive</span><span>more tolerant</span></div>
        </div>
        <div class="row"><label>Network</label><b class="mono" id="cNet">&mdash;</b></div>
        <div class="row"><label>Signal</label><b class="mono" id="cRssi">&mdash;</b></div>
        <div class="row"><label>Node time</label><b class="mono" id="cTime">&mdash;</b></div>
        <div class="row"><label>Reboot node</label><button class="btn sm danger" id="rebootBtn">Restart</button></div>
      </section>
    </div>
  </div>

  <footer>Laser Perimeter &middot; ESP32 &middot; <span id="fIp">&mdash;</span></footer>
</div>

<div id="toast" role="status" aria-live="polite"></div>

<script>
var $=function(s){return document.querySelector(s)},
    $$=function(s){return document.querySelectorAll(s)};
var hist=[], armed=true, dragging=false, fails=0, lastThr=2000;

function toast(m){var t=$('#toast');t.textContent=m;t.classList.add('show');
  clearTimeout(t._t);t._t=setTimeout(function(){t.classList.remove('show')},2500);}

function api(p){return fetch(p,{cache:'no-store'}).then(function(r){
  if(!r.ok)throw new Error(r.status);return r.json();});}

function esc(s){return s.replace(/[<>&]/g,function(c){
  return {'<':'&lt;','>':'&gt;','&':'&amp;'}[c];});}

function fmtUp(ms){var s=Math.floor(ms/1000),d=Math.floor(s/86400),
  h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);
  return d?d+'d '+h+'h':h?h+'h '+m+'m':m?m+'m '+(s%60)+'s':(s%60)+'s';}

var TXT={
  DISARMED :['System disarmed','Monitoring is paused. No alerts will be sent.'],
  ARMED    :['Perimeter secure','Beam intact. Watching for intrusions.'],
  INTRUSION:['Intrusion detected','Beam broken — siren active, alerts dispatched.'],
  COOLDOWN :['Cooling down','Alarm finished. Re-arming shortly.'],
  REARMING :['Re-arming','Confirming sensor state before going live.']
};

function render(d){
  document.body.dataset.state=d.state;
  var t=TXT[d.state]||['Unknown',''];
  $('#stateTitle').textContent=t[0];
  $('#stateDesc').textContent=t[1];
  $('#badge').textContent=d.state.toLowerCase();

  armed=d.armed;
  $('#armBtn').textContent=armed?'Disarm':'Arm';
  $('#armBtn').className='btn'+(armed?'':' primary');
  $('#silenceBtn').disabled=(d.state!=='INTRUSION');
  $('#testBtn').disabled=d.busy;

  $('#tSensor').textContent=d.ldr;
  $('#tThr').textContent=d.threshold;
  $('#tIntr').textContent=d.intrusions;
  $('#tLast').textContent=(d.lastAt&&d.lastAt!=='--')?'last '+d.lastAt:'';
  $('#tUp').textContent=fmtUp(d.uptime);

  $('#gFill').style.width=Math.min(100,d.ldr/4095*100)+'%';
  $('#gMark').style.left=(d.threshold/4095*100)+'%';
  $('#gVal').textContent=d.ldr+' / '+d.threshold;
  var bt=$('#beamTxt');
  bt.textContent=d.broken?'beam broken':'beam intact';
  bt.style.color=d.broken?'var(--bad)':'var(--txt3)';

  $('#cEmail').textContent='SMTP · '+d.sent.email+' sent';
  $('#cTg').textContent='Bot API · '+d.sent.telegram+' sent';
  $('#cTw').textContent='REST API · '+d.sent.twilio+' sent';
  Array.prototype.forEach.call($$('.sw'),function(s){
    var on=!!d.ch[s.dataset.ch];
    s.classList.toggle('on',on);
    s.setAttribute('aria-checked',on?'true':'false');
  });

  lastThr=d.threshold;
  if(!dragging){$('#thr').value=d.threshold;$('#thrVal').textContent=d.threshold;}
  $('#cNet').textContent=d.ssid||'—';
  $('#cRssi').textContent=d.rssi+' dBm';
  $('#cTime').textContent=d.time;
  $('#fIp').textContent=d.ip;

  hist=d.hist;
  drawChart();

  var lg=$('#log');
  if(!d.log.length){lg.innerHTML='<div class="empty">No events yet</div>';}
  else{
    lg.innerHTML=d.log.map(function(e){
      return '<div class="lrow l'+e.l+'"><i></i><time>'+e.t+'</time><span>'+esc(e.m)+'</span></div>';
    }).join('');
  }
  $('#logCount').textContent=d.log.length?d.log.length+' events':'';
}

function drawChart(){
  var c=$('#chart'),dpr=window.devicePixelRatio||1,
      w=c.clientWidth,h=c.clientHeight;
  if(!w||!h)return;
  c.width=w*dpr;c.height=h*dpr;
  var x=c.getContext('2d');
  x.setTransform(dpr,0,0,dpr,0,0);
  x.clearRect(0,0,w,h);
  if(hist.length<2)return;

  var cs=getComputedStyle(document.body),
      ac=cs.getPropertyValue('--accent').trim(),
      max=4095,
      px=function(i){return i/(hist.length-1)*w;},
      py=function(v){return h-5-(v/max)*(h-12);};

  x.strokeStyle='#eef1f5';x.lineWidth=1;
  for(var i=1;i<4;i++){var y=Math.round(h/4*i)+.5;
    x.beginPath();x.moveTo(0,y);x.lineTo(w,y);x.stroke();}

  x.strokeStyle='#dc2626';x.globalAlpha=.55;x.setLineDash([4,4]);
  x.beginPath();x.moveTo(0,py(lastThr));x.lineTo(w,py(lastThr));x.stroke();
  x.setLineDash([]);x.globalAlpha=1;

  var g=x.createLinearGradient(0,0,0,h);
  g.addColorStop(0,ac+'30');g.addColorStop(1,ac+'00');
  x.beginPath();x.moveTo(0,h);
  for(var j=0;j<hist.length;j++)x.lineTo(px(j),py(hist[j]));
  x.lineTo(w,h);x.closePath();x.fillStyle=g;x.fill();

  x.beginPath();
  for(var k=0;k<hist.length;k++){k?x.lineTo(px(k),py(hist[k])):x.moveTo(0,py(hist[0]));}
  x.strokeStyle=ac;x.lineWidth=2;x.lineJoin='round';x.lineCap='round';x.stroke();

  x.beginPath();x.arc(px(hist.length-1),py(hist[hist.length-1]),3.5,0,7);
  x.fillStyle=ac;x.fill();
  x.strokeStyle='#fff';x.lineWidth=1.5;x.stroke();
}

function setLink(on){
  $('#link').className='link '+(on?'on':'off');
  $('#linkTxt').textContent=on?'live':'offline';
  if(!on){
    $('#stateTitle').textContent='Node unreachable';
    $('#stateDesc').textContent='Lost connection to the ESP32. Retrying…';
  }
}

function poll(){
  return api('/api/status').then(function(d){render(d);fails=0;setLink(true);})
    .catch(function(){if(++fails>1)setLink(false);});
}

$('#armBtn').onclick=function(){api('/api/arm?state='+(armed?0:1))
  .then(function(){toast(armed?'System disarmed':'System armed');poll();});};
$('#silenceBtn').onclick=function(){api('/api/silence')
  .then(function(){toast('Alarm silenced');poll();});};
$('#testBtn').onclick=function(){api('/api/test?ch=all')
  .then(function(){toast('Test alert dispatched');poll();});};
$('#rebootBtn').onclick=function(){
  if(!confirm('Restart the ESP32 node?'))return;
  api('/api/reboot').catch(function(){});
  toast('Rebooting…');setLink(false);};

Array.prototype.forEach.call($$('[data-test]'),function(b){
  b.onclick=function(){api('/api/test?ch='+b.dataset.test)
    .then(function(){toast(b.dataset.test+' test sent');poll();});};});

Array.prototype.forEach.call($$('.sw'),function(s){
  s.onclick=function(){
    var on=!s.classList.contains('on');
    s.classList.toggle('on',on);
    s.setAttribute('aria-checked',on?'true':'false');
    api('/api/config?'+s.dataset.ch+'='+(on?1:0))
      .then(function(){toast(s.dataset.ch+(on?' enabled':' disabled'));});};});

$('#thr').oninput=function(e){dragging=true;$('#thrVal').textContent=e.target.value;};
$('#thr').onchange=function(e){
  var v=e.target.value;
  api('/api/config?threshold='+v).then(function(){
    dragging=false;toast('Threshold set to '+v);poll();});};

window.addEventListener('resize',drawChart);
poll();setInterval(poll,700);
</script></body></html>
)rawliteral";

// ============================ WEB HANDLERS =================================
void handleRoot() {
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleStatus() {
  String j = "{";
  j += "\"state\":\""   + String(stateName()) + "\",";
  j += "\"armed\":"     + String(wantArmed ? "true" : "false") + ",";
  j += "\"ldr\":"       + String(sensorValue) + ",";
  j += "\"threshold\":" + String(threshold) + ",";
  j += "\"broken\":"    + String(isBeamBroken() ? "true" : "false") + ",";
  j += "\"busy\":"      + String(alertInProgress ? "true" : "false") + ",";
  j += "\"uptime\":"    + String(millis()) + ",";
  j += "\"rssi\":"      + String(WiFi.RSSI()) + ",";
  j += "\"ip\":\""      + WiFi.localIP().toString() + "\",";
  j += "\"ssid\":\""    + String(WiFi.SSID()) + "\",";
  j += "\"time\":\""    + clockString() + "\",";
  j += "\"intrusions\":" + String(intrusionCount) + ",";
  j += "\"lastAt\":\"" + lastIntrusionAt + "\",";
  j += "\"sent\":{\"email\":" + String(sentEmail) +
       ",\"telegram\":" + String(sentTelegram) +
       ",\"twilio\":"   + String(sentTwilio) + "},";
  j += "\"ch\":{\"email\":" + String(channelEmail ? "true" : "false") +
       ",\"telegram\":"     + String(channelTelegram ? "true" : "false") +
       ",\"twilio\":"       + String(channelTwilio ? "true" : "false") + "},";

  j += "\"hist\":[";
  for (int i = 0; i < HIST_LEN; i++) {
    if (i) j += ",";
    j += String(sensorHist[(histIdx + i) % HIST_LEN]);
  }
  j += "],";

  j += "\"log\":[";
  portENTER_CRITICAL(&logMux);
  int head = logHead, count = logCount;
  portEXIT_CRITICAL(&logMux);
  for (int i = 0; i < count; i++) {                 // newest first
    int idx = (head - 1 - i + LOG_SIZE * 2) % LOG_SIZE;
    if (i) j += ",";
    j += "{\"t\":\"" + String(eventLog[idx].ts) + "\",\"m\":\"" +
         jsonEsc(eventLog[idx].msg) + "\",\"l\":" + String(eventLog[idx].level) + "}";
  }
  j += "]}";

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

void goDisarmed() {
  currentState = DISARMED;
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(RED_LED, LOW);
  digitalWrite(GREEN_LED, LOW);
}

void handleArm() {
  bool on = (server.arg("state") != "0");
  wantArmed = on;
  saveConfig();

  if (on) {
    logEvent(1, "System ARMED via web console");
    currentState   = REARM_BEEP;
    beepCount      = 0;
    buzzerState    = false;
    blinkTimer     = millis();
  } else {
    logEvent(2, "System DISARMED via web console");
    goDisarmed();
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleSilence() {
  if (currentState == ALARM || currentState == COOLDOWN_SOUND) {
    digitalWrite(BUZZER_PIN, LOW);
    currentState   = COOLDOWN_WAIT;
    stateStartTime = millis();
    logEvent(0, "Alarm silenced via web console");
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleConfig() {
  if (server.hasArg("threshold")) {
    int v = server.arg("threshold").toInt();
    if (v >= 50 && v <= 4095) {
      threshold = v;
      logEvent(0, "Threshold set to " + String(v));
    }
  }
  if (server.hasArg("email"))    channelEmail    = (server.arg("email")    != "0");
  if (server.hasArg("telegram")) channelTelegram = (server.arg("telegram") != "0");
  if (server.hasArg("twilio"))   channelTwilio   = (server.arg("twilio")   != "0");
  saveConfig();
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleTest() {
  String ch = server.arg("ch");
  uint8_t mask = 0;
  if      (ch == "email")    mask = CH_EMAIL;
  else if (ch == "telegram") mask = CH_TELEGRAM;
  else if (ch == "twilio")   mask = CH_TWILIO;
  else                       mask = enabledChannelMask();

  logEvent(0, "Test alert requested (" + (ch.length() ? ch : String("all")) + ")");
  dispatchAlerts(mask, true);
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleReboot() {
  server.send(200, "application/json", "{\"ok\":true}");
  delay(200);
  ESP.restart();
}

void setupWebServer() {
  server.on("/",            handleRoot);
  server.on("/api/status",  handleStatus);
  server.on("/api/arm",     handleArm);
  server.on("/api/silence", handleSilence);
  server.on("/api/config",  handleConfig);
  server.on("/api/test",    handleTest);
  server.on("/api/reboot",  handleReboot);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();
}

// ============================ SETUP ========================================
void setup() {
  Serial.begin(115200);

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

  loadConfig();
  sensorValue = analogRead(LDR_PIN);
  for (int i = 0; i < HIST_LEN; i++) sensorHist[i] = sensorValue;
  currentState = wantArmed ? IDLE : DISARMED;

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 15000) {
    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi Connected!");
    Serial.println("Dashboard: http://" + WiFi.localIP().toString());
    setupTime();
    smtp.debug(0);

    if (MDNS.begin(MDNS_NAME)) {
      MDNS.addService("http", "tcp", 80);
      Serial.println("Also at: http://" + String(MDNS_NAME) + ".local");
    }
    logEvent(1, "Online at " + WiFi.localIP().toString());
  } else {
    Serial.println("\nWiFi connection failed, running without alerts");
    logEvent(2, "WiFi failed - alerts unavailable");
  }

  setupWebServer();
  logEvent(0, wantArmed ? "Boot complete - system armed" : "Boot complete - system disarmed");
}

// ============================ LOOP =========================================
void loop() {
  server.handleClient();

  // --- sensor sampling (smoothed) ---
  if (millis() - lastSample >= 20) {
    lastSample = millis();
    long sum = 0;
    for (int i = 0; i < 4; i++) sum += analogRead(LDR_PIN);
    sensorValue = sum / 4;
  }
  if (millis() - lastHist >= 250) {
    lastHist = millis();
    sensorHist[histIdx] = (uint16_t)sensorValue;
    histIdx = (histIdx + 1) % HIST_LEN;
  }

  switch (currentState) {

    case DISARMED:
      digitalWrite(RED_LED,    LOW);
      digitalWrite(BUZZER_PIN, LOW);
      // slow "standby" breathing on the green LED
      if (millis() - blinkTimer >= 1200) {
        blinkTimer      = millis();
        greenBlinkState = !greenBlinkState;
        digitalWrite(GREEN_LED, greenBlinkState);
      }
      break;

    case IDLE:
      digitalWrite(RED_LED,    LOW);
      digitalWrite(GREEN_LED,  HIGH);
      digitalWrite(BUZZER_PIN, LOW);

      if (isBeamBroken()) {
        intrusionCount++;
        lastIntrusionAt = clockString();
        logEvent(3, "INTRUSION DETECTED (sensor " + String(sensorValue) + ")");
        currentState   = ALARM;
        stateStartTime = millis();
        alertSent      = false;
      }
      break;

    case ALARM:
      digitalWrite(GREEN_LED, LOW);
      digitalWrite(RED_LED,   HIGH);

      if (!alertSent) {
        dispatchAlerts(enabledChannelMask(), false);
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
        if (!wantArmed) { goDisarmed(); break; }
        logEvent(1, "SYSTEM ARMED AGAIN");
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

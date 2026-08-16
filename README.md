# Laser Perimeter — ESP32 Intruder Detection Node

A WiFi-connected laser tripwire security node built on ESP32. It watches a
laser/LDR receiver, sounds a local alarm on a broken beam, dispatches alerts
over Email, Telegram, and Twilio SMS, and serves a live web dashboard for
arming, monitoring, and configuration — no app or cloud account needed.

This folder (`scripts/code/`) is the current, actively developed version of
the project. It supersedes the earlier standalone sketches (`alram_detected`,
`telegram`, `with_wifi`) that used to live under `scripts/`.

> Looking for how the dashboard and states actually work? See
> [`docs/UI_GUIDE.md`](docs/UI_GUIDE.md) and [`docs/WORKFLOW.md`](docs/WORKFLOW.md).

## Features

- **Laser tripwire detection** — LDR/receiver on an analog pin, smoothed
  sensor reading, configurable trigger threshold.
- **Local alarm** — buzzer + red/green status LEDs driven by a state machine
  (armed / intrusion / cooldown / re-arming).
- **Three alert channels**, each independently toggleable:
  - Gmail SMTP email
  - Telegram bot message
  - Twilio SMS
- **Built-in web console** at `http://<device-ip>/` or `http://laser.local`
  — live sensor chart, event log, arm/disarm, silence, per-channel test
  buttons, threshold slider, and reboot — all from a phone or laptop browser,
  no companion app.
- **Persisted configuration** — threshold, which channels are enabled, and
  armed/disarmed state survive a reboot (stored in ESP32 NVS via
  `Preferences`).
- **Non-blocking alert dispatch** — alerts are sent from a background task on
  the second core so the web UI and sensor loop never stall waiting on a
  slow SMTP/HTTP call.

## Hardware

| Component        | ESP32 Pin | Notes                    |
|-------------------|-----------|--------------------------|
| Laser/LDR sensor  | GPIO 34   | Input-only ADC pin       |
| Buzzer            | GPIO 18   |                          |
| Red LED (alarm)   | GPIO 19   |                          |
| Green LED (armed) | GPIO 21   |                          |

## Requirements

- Arduino IDE (or arduino-cli) with the **ESP32 board package** installed.
- Libraries (install via Library Manager):
  - `ESP-Mail-Client` (Mobizt) — for SMTP email
  - Everything else (`WiFi`, `WiFiClientSecure`, `HTTPClient`, `WebServer`,
    `ESPmDNS`, `Preferences`, `esp_task_wdt`) ships with the ESP32 core.
- A Gmail account with an **App Password** (not your normal password —
  Google requires 2FA + an app-specific password for SMTP).
- A Telegram bot token + chat ID (create a bot via [@BotFather](https://t.me/BotFather)).
- A Twilio account (trial is fine — see the Twilio section below).

## Setup

1. Open `code.ino` in the Arduino IDE.
2. Fill in the config constants near the top of the file:
   - `ssid` / `password` — your WiFi network
   - `senderEmail` / `senderPassword` / `recipientEmail` — Gmail + app password
   - `botToken` / `chatID` — Telegram bot
   - `TWILIO_ACCOUNT_SID` / `TWILIO_AUTH_TOKEN` / `TWILIO_FROM_NUMBER` /
     `TWILIO_TO_NUMBER` — Twilio credentials and numbers
   - `GMT_OFFSET_SEC` — your timezone offset in seconds (defaults to Nepal,
     +05:45)
3. Select **ESP32 Dev Module** as the board and the correct COM port.
4. Upload, then open the Serial Monitor at **115200 baud** to watch it boot
   and connect to WiFi.
5. Once connected, the console prints the dashboard URL — open it in a
   browser: `http://<device-ip>/` or `http://laser.local`.

### Twilio trial accounts

Twilio trial accounts **cannot send custom SMS text** — every `Body` must be
one of Twilio's fixed template keywords (this is what error `572006 Invalid
template name` means if you see it). The firmware handles this via
`TWILIO_TRIAL_MODE` near the Twilio config block:

```cpp
const bool  TWILIO_TRIAL_MODE     = true;
const char* TWILIO_TEMPLATE_BODY  = "sms_account_alerts";
```

While `true`, every Twilio SMS sends the fixed template text instead of the
real intrusion details (those still go out in full over email/Telegram).
Once you add billing to the Twilio account, set `TWILIO_TRIAL_MODE` to
`false` to send the real alert body over SMS too. Trial accounts can also
only text **verified** numbers — verify `TWILIO_TO_NUMBER` under Twilio
Console → Phone Numbers → Verified Caller IDs.

## Project layout

```
scripts/code/
├── code.ino     — firmware: sensor loop, alert channels, web server, dashboard HTML
├── README.md    — this file
└── docs/
    ├── UI_GUIDE.md   — what every element in the web dashboard does
    └── WORKFLOW.md   — state machine, alert dispatch flow, and API reference
```


copyright: Team of IoT Laser Based Security Systme


# Web Console UI Guide

The dashboard is served directly by the ESP32 (`code.ino`, `INDEX_HTML`) at
`http://<device-ip>/` or `http://laser.local`. It's a single static page that
polls `/api/status` every 700ms and re-renders — no build step, no app.

This guide walks through every element on the page, top to bottom.

## Header

| Element | Meaning |
|---|---|
| **Laser Perimeter** mark + title | Static branding, no interaction. |
| Connection pill (top right) | Shows **live** (green, pulsing dot) when the last `/api/status` poll succeeded, or **offline** (red dot) after two consecutive failed polls — e.g. the ESP32 lost WiFi or rebooted. |

## Hero card

The large card at the top reflects the current system **state**:

| State shown | Meaning |
|---|---|
| Connecting | Initial load, before the first successful poll. |
| System disarmed | Monitoring paused — beam breaks are ignored, no alerts fire. |
| Perimeter secure | Armed and idle — beam intact, watching. |
| Intrusion detected | Beam is currently broken — siren active, alerts dispatching. |
| Cooling down | Alarm just finished, waiting before re-arming. |
| Re-arming | Confirming the beam is clear again before returning to "secure". |
| Node unreachable | Shown instead of the above if the connection is lost. |

The colored accent stripe on the left edge of the card (and the small status
badge) changes color with state: green = secure, red = intrusion, amber =
cooldown/re-arming, gray = disarmed.

**Buttons:**

- **Arm / Disarm** — toggles monitoring. Calls `/api/arm?state=1|0`. Disarming
  immediately silences the buzzer and turns off both LEDs; arming triggers a
  short two-beep "re-arm" sequence before going live. This choice is
  persisted, so it survives a reboot.
- **Silence** — only enabled while state is "Intrusion detected". Cuts the
  buzzer immediately and moves straight to the cooldown phase, without
  affecting whether alerts already fired. Calls `/api/silence`.
- **Test alert** — fires a test message through every *currently enabled*
  channel (does **not** require the beam to actually be broken). Useful for
  confirming email/Telegram/Twilio are configured correctly. Calls
  `/api/test?ch=all` and is disabled while a dispatch is already in
  progress.

## Stat tiles

Four at-a-glance numbers, updated on every poll:

- **Sensor** — the current smoothed raw ADC reading (0–4095).
- **Threshold** — the current trigger threshold (also shown/edited in the
  Configuration panel below).
- **Intrusions** — total intrusion count since last boot, with a small
  "last <time>" caption underneath once one has occurred.
- **Uptime** — time since the ESP32 last booted, formatted as `Xd Xh`,
  `Xh Xm`, `Xm Xs`, or `Xs` depending on magnitude.

## Beam monitor panel

- **Gauge bar** — a horizontal bar showing the live sensor value as a
  percentage of the 0–4095 ADC range. A thin red tick marks where the
  current threshold sits on that same scale.
- **`beam intact` / `beam broken` label** — turns red when the sensor
  reading currently exceeds the threshold.
- **Chart** — a rolling window of the last 60 sensor samples (roughly the
  last 15 seconds, sampled every 250ms), drawn as a filled line graph with a
  dashed red line marking the current threshold. Useful for tuning the
  threshold against real ambient noise/flicker in the sensor reading.

## Event log panel

A scrolling list of the most recent events (newest first, up to 24 kept in
memory on the device). Each row has a timestamp and a colored dot indicating
severity:

| Dot color | Level | Used for |
|---|---|---|
| Green | info/ok | Boot messages, successful sends, arm/disarm confirmations |
| Amber | warn | A channel was skipped or failed (e.g. no WiFi, SMTP error) |
| Red | alert | An intrusion was detected |

## Alert channels panel

One row per channel — Email, Telegram, Twilio SMS — each with:

- An icon + label and a small status caption showing how many messages that
  channel has sent since boot (e.g. `SMTP · 3 sent`).
- A **Test** button — sends a test message through *just that channel*
  regardless of whether it's enabled, via `/api/test?ch=email|telegram|twilio`.
- A **toggle switch** — enables/disables that channel for real intrusion
  alerts (and for the "Test alert" button in the hero card, which sends to
  all *enabled* channels). Calls `/api/config?<channel>=1|0` and persists
  across reboots.

Toggling a channel off does not stop you from using its individual **Test**
button — the switch only controls whether it participates in real
intrusion dispatch and in "Test alert (all)".

## Configuration panel

- **Trigger threshold slider** — drag to preview a new threshold (updates
  the number live as you drag), release to commit it via
  `/api/config?threshold=<value>`. Range 100–4000. Lower = more sensitive
  (triggers on a smaller change in sensor reading), higher = more tolerant.
- **Network** — the WiFi SSID the node is currently connected to.
- **Signal** — WiFi signal strength (RSSI, in dBm; closer to 0 is stronger).
- **Node time** — the ESP32's NTP-synced clock (`HH:MM:SS`), used for all
  timestamps in the event log and in alert messages.
- **Reboot node** — restarts the ESP32 after a confirmation prompt. The
  dashboard shows "offline" until it reconnects and the page starts polling
  successfully again.

## Footer

Shows the device's current IP address for reference (e.g. if you need to
open the dashboard from a machine where `laser.local` mDNS resolution
doesn't work).

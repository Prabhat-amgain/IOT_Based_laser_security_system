# Workflow & Architecture

## State machine

The firmware runs a single state machine (`currentState`), stepped every
`loop()` iteration:

```mermaid
stateDiagram-v2
    [*] --> IDLE : boot (armed by default)
    [*] --> DISARMED : boot (if last saved state was disarmed)

    DISARMED --> REARM_BEEP : Arm via web console
    IDLE --> ALARM : beam broken (sensor > threshold)
    ALARM --> COOLDOWN_SOUND : ALARM_DURATION elapsed (5s)
    COOLDOWN_SOUND --> COOLDOWN_WAIT : COOLDOWN_SOUND_DURATION elapsed (3s)
    ALARM --> COOLDOWN_WAIT : Silence pressed
    COOLDOWN_WAIT --> REARM_BEEP : COOLDOWN_DURATION elapsed (6s), still armed
    COOLDOWN_WAIT --> DISARMED : Disarm pressed while cooling down
    REARM_BEEP --> IDLE : re-arm beep sequence complete (2 beeps)
    IDLE --> DISARMED : Disarm via web console
```

| State | Shown in UI as | LEDs / buzzer |
|---|---|---|
| `DISARMED` | System disarmed | Green LED slow breathing (1.2s), red off, buzzer off |
| `IDLE` | Perimeter secure | Green LED solid on, red off, buzzer off |
| `ALARM` | Intrusion detected | Red LED solid on, green off, buzzer beeping every 100ms — **alerts dispatched on entry** |
| `COOLDOWN_SOUND` | Cooling down | Buzzer continuous tone for 3s, green LED fast blink (300ms) |
| `COOLDOWN_WAIT` | Cooling down | Buzzer off, green LED still fast-blinking, waiting out the remaining cooldown |
| `REARM_BEEP` | Re-arming | Green LED on, buzzer gives 2 short beeps, then returns to `IDLE` |

Durations (`ALARM_DURATION`, `COOLDOWN_SOUND_DURATION`, `COOLDOWN_DURATION`)
are constants near the top of `code.ino` if you want to tune alarm length or
cooldown time.

Threshold, per-channel enable flags, and armed/disarmed intent are all
written to NVS (`Preferences`) on every change, and reloaded on boot — so a
power cycle or crash resumes in the same configuration it was left in.

## Alert dispatch flow

Alerts are triggered from two places:

1. Automatically, once, on entering `ALARM` (real intrusion).
2. On demand, via the **Test alert** button or a per-channel **Test** button
   in the UI (`/api/test`) — these use the same path with a "test" flag so
   the message body reads as a test rather than a real intrusion.

```mermaid
sequenceDiagram
    participant Loop as loop() / web handler
    participant Task as sendAlertsTask (core 0)
    Loop->>Task: dispatchAlerts(channelMask, isTest)
    Note over Loop: Non-blocking - loop() and the web<br/>server keep running immediately
    Task->>Task: build message body (intrusion details or test text)
    Task->>Email: sendAlertEmail() if Email enabled
    Task->>Telegram: sendAlertTelegram() if Telegram enabled
    Task->>Twilio: sendAlertTwilio() if Twilio enabled
    Task-->>Loop: alertInProgress = false (task deletes itself)
```

Key points:

- `dispatchAlerts()` refuses a new dispatch while one is already in flight
  (`alertInProgress`), so rapid re-triggers or button mashing can't stack up
  parallel HTTP/SMTP sessions.
- The task runs pinned to **core 0**, separate from the core running
  `loop()` and the web server — a slow SMTP handshake or Twilio request
  never blocks sensor sampling, the buzzer/LED timing, or the dashboard.
- Each channel function is independent and best-effort: if Email fails,
  Telegram and Twilio still get attempted, and the failure is written to
  the event log (and full HTTP response body printed to Serial) rather than
  aborting the whole dispatch.
- **Twilio trial accounts** can't send custom text (see the main
  [README](../README.md#twilio-trial-accounts)) — while `TWILIO_TRIAL_MODE`
  is `true`, the SMS body is always the fixed template keyword regardless of
  whether it's a real intrusion or a test.

## Web API reference

All endpoints return JSON and are called by the dashboard's JS — useful for
scripting your own polling/automation too.

| Endpoint | Method | Params | Purpose |
|---|---|---|---|
| `/` | GET | — | Serves the dashboard HTML. |
| `/api/status` | GET | — | Full system snapshot: state, armed flag, sensor value/threshold, busy flag, uptime, WiFi RSSI/SSID/IP, clock, intrusion count + last time, per-channel sent counts and enabled flags, 60-sample sensor history, and the event log. Polled every 700ms by the UI. |
| `/api/arm` | GET | `state=1\|0` | Arms (`1`) or disarms (`0`) the system. Persisted. |
| `/api/silence` | GET | — | Silences an active alarm and moves to cooldown. No-op outside `ALARM`/`COOLDOWN_SOUND`. |
| `/api/config` | GET | `threshold`, `email`, `telegram`, `twilio` (any subset) | Updates one or more settings; unspecified params are left unchanged. Persisted. |
| `/api/test` | GET | `ch=email\|telegram\|twilio\|all` (default `all`) | Dispatches a test alert through the given channel(s), regardless of that channel's enabled flag. |
| `/api/reboot` | GET | — | Restarts the ESP32 after a short delay. |

Every response is `{"ok":true}` except `/api/status`, which returns the full
state object described above.

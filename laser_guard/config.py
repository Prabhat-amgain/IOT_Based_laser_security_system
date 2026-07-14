# ==============================================================================
# config.py — Application-Wide Constants & Configuration
# ==============================================================================
# All constants are defined here and imported by the rest of the project.
# DO NOT change values — they match the original application exactly.
# ==============================================================================

# ── Database ───────────────────────────────────────────────────────────────────
DB_PATH = "laser_guard_events.db"

# ── HTTP Gateway ───────────────────────────────────────────────────────────────
WEBHOOK_SECRET = "laserguard2024"   # Shared secret for Wi-Fi ESP32 endpoints
HTTP_GATEWAY_HOST = "0.0.0.0"
HTTP_GATEWAY_PORT = 8000

# ── MQTT Broker ────────────────────────────────────────────────────────────────
MQTT_BROKER_HOST = "localhost"
MQTT_BROKER_PORT = 1883
MQTT_DEFAULT_TOPIC = "laser/guard"

# ── Serial ─────────────────────────────────────────────────────────────────────
SERIAL_RETRY_DELAY = 3   # Seconds between reconnect attempts on serial error
MQTT_RETRY_DELAY   = 3   # Seconds between reconnect attempts on MQTT error

# ── Payload Keywords ───────────────────────────────────────────────────────────
KEYWORD_INTRUSION = "INTRUSION"
KEYWORD_PING      = "PING"

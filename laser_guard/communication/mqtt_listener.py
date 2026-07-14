# ==============================================================================
# communication/mqtt_listener.py — MQTT Listener
# ==============================================================================
# Background thread that connects to a local MQTT broker, subscribes to the
# configured topic, and dispatches intrusion or heartbeat events to the manager.
# Logic, callback API version handling, and retry behaviour are identical to the
# original mqtt_dash.py.
# ==============================================================================

import time
import paho.mqtt.client as mqtt

from core.manager import IoTBackgroundManager
from config import (
    MQTT_BROKER_HOST,
    MQTT_BROKER_PORT,
    MQTT_RETRY_DELAY,
    KEYWORD_INTRUSION,
    KEYWORD_PING,
)


def run_mqtt_listener(manager: IoTBackgroundManager, topic: str) -> None:
    """
    Background loop that connects to an MQTT broker and listens for messages.

    Runs until the manager is stopped or the comm mode changes away from "MQTT".
    Handles both paho-mqtt ≥1.6 (CallbackAPIVersion.VERSION2) and older builds
    via an AttributeError fallback.  On any connection error it logs the failure
    and waits MQTT_RETRY_DELAY seconds before retrying.
    """
    while manager.running and manager.current_comm_mode == "MQTT":
        try:
            # ── Client creation — support old and new paho-mqtt API ────────────
            try:
                client = mqtt.Client(callback_api_version=mqtt.CallbackAPIVersion.VERSION2)
            except AttributeError:
                client = mqtt.Client()

            # ── Callbacks ─────────────────────────────────────────────────────
            def on_connect(client, userdata, flags, rc, properties=None):
                if str(rc) == "0" or rc == 0:
                    manager.log_event(
                        f"MQTT Connected to {MQTT_BROKER_HOST}", "MQTT Channel", "CONNECTED"
                    )
                    client.subscribe(topic)
                else:
                    manager.log_event(
                        f"MQTT Connection Failed (rc={rc})", "MQTT Channel", "ERROR"
                    )

            def on_message(client, userdata, msg):
                try:
                    raw_payload = msg.payload.decode("utf-8", errors="ignore").strip()
                    if KEYWORD_INTRUSION in raw_payload:
                        manager.trigger_intrusion("MQTT Sensor")
                    elif KEYWORD_PING in raw_payload:
                        manager.register_heartbeat("MQTT Sensor")
                except Exception:
                    pass

            client.on_connect = on_connect
            client.on_message = on_message

            # ── Connect and run the network loop in a background thread ────────
            client.connect(MQTT_BROKER_HOST, MQTT_BROKER_PORT, 60)
            client.loop_start()

            while manager.running and manager.current_comm_mode == "MQTT":
                time.sleep(0.1)

            client.loop_stop()
            client.disconnect()

        except Exception as e:
            manager.log_event("MQTT Interface Error — Retrying", "MQTT Channel", str(e))
            time.sleep(MQTT_RETRY_DELAY)

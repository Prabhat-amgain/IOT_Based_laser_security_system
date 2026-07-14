# ==============================================================================
# communication/serial_listener.py — Wired Serial Listener
# ==============================================================================
# Background thread that reads lines from a USB/serial hardware controller and
# dispatches intrusion or heartbeat events to the IoTBackgroundManager.
# Logic and retry behaviour are identical to the original mqtt_dash.py.
# ==============================================================================

import time
import serial

from core.manager import IoTBackgroundManager
from config import SERIAL_RETRY_DELAY, KEYWORD_INTRUSION, KEYWORD_PING


def run_serial_listener(manager: IoTBackgroundManager, port: str, baud_rate: int) -> None:
    """
    Background loop that reads data off the hardware USB controller with retry.

    Runs until the manager is stopped, the comm mode changes away from "Wired",
    or the active port changes.  On any serial error it logs the failure and
    waits SERIAL_RETRY_DELAY seconds before attempting to reconnect.
    """
    while (
        manager.running
        and manager.current_comm_mode == "Wired"
        and manager.current_port == port
    ):
        try:
            ser = serial.Serial(port, baud_rate, timeout=1)
            manager.log_event(f"Serial Connected to {port}", "Wired Channel", "CONNECTED")

            while (
                manager.running
                and manager.current_comm_mode == "Wired"
                and manager.current_port == port
            ):
                if ser.in_waiting > 0:
                    try:
                        raw_line = ser.readline().decode("utf-8", errors="ignore").strip()
                        if KEYWORD_INTRUSION in raw_line:
                            manager.trigger_intrusion("Wired (Serial)")
                        elif KEYWORD_PING in raw_line:
                            manager.register_heartbeat("Wired (Serial)")
                    except Exception:
                        pass
                time.sleep(0.1)

            ser.close()

        except Exception as e:
            manager.log_event("Serial Interface Error — Retrying", "Wired Channel", str(e))
            time.sleep(SERIAL_RETRY_DELAY)

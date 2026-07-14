# ==============================================================================
# core/manager.py — IoTBackgroundManager
# ==============================================================================
# Central coordinator that owns the in-memory event list, the SQLite persistence
# helpers, all thread references, and the public API used by every other layer.
# Behaviour and public interface are identical to the original mqtt_dash.py.
# ==============================================================================

import threading
import time
from datetime import datetime

from core.database import init_db, load_events_from_db, persist_event, clear_all_events


class IoTBackgroundManager:
    """Manages background tracking for Serial and Wi-Fi data channels."""

    def __init__(self):
        self._lock = threading.Lock()          # Guards self.events list
        self.events: list[dict] = []
        self.last_heartbeat = time.time()
        self.intrusion_flag = False
        self.running = False
        self.current_comm_mode = "Wired"
        self.current_port = None
        self.serial_thread = None
        self.mqtt_thread = None

        # Initialise persistence and restore history
        init_db()
        self._load_from_db()
        self.log_event("System Initialized", "Dashboard", "OK")

    # ── Private persistence helpers ────────────────────────────────────────────

    def _load_from_db(self) -> None:
        """Restore historical events from SQLite on startup."""
        rows = load_events_from_db()
        with self._lock:
            self.events = rows

    def _persist_event(self, timestamp: str, event_type: str, source: str, status: str) -> None:
        """Append one row to SQLite (called while the lock is held)."""
        persist_event(timestamp, event_type, source, status)

    # ── Public API ─────────────────────────────────────────────────────────────

    def log_event(self, event_type: str, source: str, status: str) -> None:
        """Record an event in memory and persist it to SQLite."""
        timestamp = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
        with self._lock:
            self.events.append({
                "Timestamp": timestamp,
                "Event Type": event_type,
                "Source": source,
                "Status": status,
            })
            self._persist_event(timestamp, event_type, source, status)

    def trigger_intrusion(self, source: str) -> None:
        """Flag an active intrusion, refresh the heartbeat, and log the event."""
        self.intrusion_flag = True
        self.last_heartbeat = time.time()
        self.log_event("INTRUSION DETECTED", source, "CRITICAL")

    def register_heartbeat(self, source: str) -> None:
        """Update the last-seen heartbeat timestamp and log the pulse."""
        self.last_heartbeat = time.time()
        self.log_event("Heartbeat Pulse", source, "ACTIVE")

    def clear_log(self) -> None:
        """Wipe all events from memory and disk, then log the clear action."""
        with self._lock:
            self.events = []
        clear_all_events()
        self.log_event("Log Cleared", "User Interface", "OK")

    def get_events_snapshot(self) -> list[dict]:
        """Return a thread-safe copy of the current events list."""
        with self._lock:
            return list(self.events)

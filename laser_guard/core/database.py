# ==============================================================================
# core/database.py — SQLite Persistence Layer
# ==============================================================================
# All direct SQLite interactions live here so the rest of the application never
# touches the database directly.  Schema, queries, and error-suppression
# behaviour are preserved identically from the original mqtt_dash.py.
# ==============================================================================

import sqlite3
from config import DB_PATH


def init_db() -> None:
    """Create the SQLite events table if it does not already exist."""
    con = sqlite3.connect(DB_PATH)
    con.execute("""
        CREATE TABLE IF NOT EXISTS events (
            id        INTEGER PRIMARY KEY AUTOINCREMENT,
            timestamp TEXT    NOT NULL,
            event_type TEXT   NOT NULL,
            source    TEXT    NOT NULL,
            status    TEXT    NOT NULL
        )
    """)
    con.commit()
    con.close()


def load_events_from_db() -> list[dict]:
    """
    Restore historical events from SQLite on startup.

    Returns a list of event dicts ordered by insertion id, or an empty list
    if the database cannot be read (errors are silently suppressed, preserving
    original behaviour).
    """
    try:
        con = sqlite3.connect(DB_PATH)
        rows = con.execute(
            "SELECT timestamp, event_type, source, status FROM events ORDER BY id"
        ).fetchall()
        con.close()
        return [
            {"Timestamp": r[0], "Event Type": r[1], "Source": r[2], "Status": r[3]}
            for r in rows
        ]
    except Exception:
        return []


def persist_event(timestamp: str, event_type: str, source: str, status: str) -> None:
    """
    Append one event row to SQLite.

    Errors are silently suppressed, matching the original implementation.
    """
    try:
        con = sqlite3.connect(DB_PATH)
        con.execute(
            "INSERT INTO events (timestamp, event_type, source, status) VALUES (?,?,?,?)",
            (timestamp, event_type, source, status),
        )
        con.commit()
        con.close()
    except Exception:
        pass


def clear_all_events() -> None:
    """
    Delete every row from the events table.

    Errors are silently suppressed, matching the original implementation.
    """
    try:
        con = sqlite3.connect(DB_PATH)
        con.execute("DELETE FROM events")
        con.commit()
        con.close()
    except Exception:
        pass

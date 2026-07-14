# ==============================================================================
# core/state.py — Shared Global State
# ==============================================================================
# Holds the module-level pointer to the IoTBackgroundManager instance so that
# the native HTTP server thread (which cannot use Streamlit session state) can
# reach the manager.  This mirrors the original SYS_MGR_SHARED global exactly.
# ==============================================================================

from __future__ import annotations
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from core.manager import IoTBackgroundManager

# Shared pointer — set by app.py after initialize_system_backend() returns.
# The HTTP handler imports this module and reads SYS_MGR_SHARED at request time.
SYS_MGR_SHARED: "IoTBackgroundManager | None" = None

# ==============================================================================
# ui/fragments.py — Streamlit Fragment Components
# ==============================================================================
# Contains @st.fragment-decorated functions that auto-refresh sub-sections of
# the page without triggering a full rerun.
# Logic, polling interval, and session-state keys are identical to the original.
# ==============================================================================

import time

import streamlit as st

from core.manager import IoTBackgroundManager
from communication.network_utils import get_local_ip


def build_status_and_metrics_fragment(
    sys_mgr: IoTBackgroundManager,
    system_armed: bool,
    operation_mode: str,
    comm_mode: str,
    offline_threshold: int,
):
    """
    Define and immediately call the status/metrics fragment.

    The fragment is defined inside this function so it can close over the live
    sidebar values (system_armed, operation_mode, comm_mode, offline_threshold)
    that are re-read on every Streamlit run — exactly as the original code did
    when the fragment was defined at module scope with those names in its
    enclosing frame.

    Fragment behaviour (run_every=1, edge-trigger sync, metric layout) is
    unchanged from the original.
    """

    @st.fragment(run_every=1)
    def status_and_metrics_fragment():
        """Polls live state data and changes local elements smoothly without full-screen flicker."""

        # ── EDGE-TRIGGER SYNCHRONIZATION FOR BACKGROUND BREACHES ──────
        if "last_known_intrusion" not in st.session_state:
            st.session_state.last_known_intrusion = False

        if sys_mgr.intrusion_flag and not st.session_state.last_known_intrusion:
            st.session_state.last_known_intrusion = True
            st.rerun()
        elif not sys_mgr.intrusion_flag and st.session_state.last_known_intrusion:
            st.session_state.last_known_intrusion = False

        _heartbeat_age  = time.time() - sys_mgr.last_heartbeat
        _offline        = _heartbeat_age > offline_threshold and system_armed
        _events_snap    = sys_mgr.get_events_snapshot()
        _total_breaches = sum(1 for e in _events_snap if e["Event Type"] == "INTRUSION DETECTED")
        _intrusion_ts   = [e["Timestamp"] for e in _events_snap if e["Event Type"] == "INTRUSION DETECTED"]
        _last_breach    = _intrusion_ts[-1] if _intrusion_ts else "No Intrusions Recorded"

        # Connection Status Container Banner Row
        with st.container(border=True):
            if not system_armed:
                st.warning("⚠️ **SYSTEM DISARMED** — Monitoring pipelines are idle. Toggle master power to initiate.")
            elif operation_mode == "Calibration Mode":
                st.markdown("#### Operational Status: `🟡 Calibration Setup Active`")
            elif _offline:
                st.markdown(f"#### Operational Status: `🔴 Target Offline (Timeout > {offline_threshold}s)`")
            else:
                st.markdown(f"#### Operational Status: `🟢 Active Channel Pipeline ({comm_mode})`")

        # Metrics Layout Row
        with st.container(border=True):
            m1, m2, m3 = st.columns(3)
            with m1:
                st.metric(label="Total Logged Perimeter Breaches", value=_total_breaches)
            with m2:
                st.metric(label="Last Breach Timestamp", value=_last_breach)
            with m3:
                st.metric(
                    label="Active Hub Address / Connection",
                    value=get_local_ip() if comm_mode == "Wireless" else "Local Hardware Link",
                )

    status_and_metrics_fragment()

# ==============================================================================
# app.py — Streamlit Entry Point
# ==============================================================================
# This file is the only module Streamlit runs directly ("streamlit run app.py").
# It:
#   1. Bootstraps the backend (manager + HTTP gateway) via the cached factory.
#   2. Renders the sidebar control panel (theme, power, comm mode, parameters).
#   3. Renders the main page header, intrusion popup, status fragment, and tabs.
#
# No application logic lives here — it is delegated to the sub-packages.
# Execution order, widget keys, and UI text are identical to the original.
# ==============================================================================

import threading
import time
from datetime import datetime

import pandas as pd
import serial.tools.list_ports
import streamlit as st

# ── Backend bootstrap ──────────────────────────────────────────────────────────
from utils.common import initialize_system_backend
import core.state as shared_state

# ── Communication workers ──────────────────────────────────────────────────────
from communication.serial_listener import run_serial_listener
from communication.mqtt_listener import run_mqtt_listener
from communication.network_utils import get_local_ip

# ── UI layers ─────────────────────────────────────────────────────────────────
from ui.theme import inject_custom_css
from ui.styles import style_log_dataframe
from ui.helpers import play_hardware_sound
from ui.dialogs import register_dialogs
from ui.fragments import build_status_and_metrics_fragment

# ── Configuration ──────────────────────────────────────────────────────────────
from config import WEBHOOK_SECRET, MQTT_DEFAULT_TOPIC


# ==============================================================================
# PAGE CONFIG — must be the first Streamlit call
# ==============================================================================

st.set_page_config(
    page_title="IoT Laser Guard Dashboard",
    page_icon="🛡️",
    layout="wide",
)


# ==============================================================================
# BACKEND INITIALISATION
# ==============================================================================

sys_mgr = initialize_system_backend()
shared_state.SYS_MGR_SHARED = sys_mgr   # Bind to global for HTTP thread access


# ==============================================================================
# SIDEBAR CONTROL PANEL
# ==============================================================================

with st.sidebar:
    st.title("🛡️ Core Controls")
    st.caption("System parameters and visual controls.")
    st.markdown("---")

    # ── Theme selector ─────────────────────────────────────────────────────────
    with st.container(border=True):
        st.markdown("**Interface Configuration**")
        ui_theme = st.selectbox(
            "Dashboard Theme Mode",
            ["Dark Mode", "Light Mode"],
            index=0,
            help="Switch instantly between high-contrast light and dark minimalist presets."
        )

    # Inject theme CSS immediately after the selection widget
    inject_custom_css(ui_theme)

    st.markdown("---")

    # ── Master power toggle ────────────────────────────────────────────────────
    with st.container(border=True):
        st.markdown("**Master Power**")
        system_armed = st.toggle(
            "System Power (ARM / DISARM)",
            value=False,
            help="Arms or shuts down data monitoring pipelines.",
        )
        sys_mgr.running = system_armed

    st.markdown("---")

    # ── Communication mode and operation mode ──────────────────────────────────
    with st.container(border=True):
        st.markdown("**Link Configuration**")
        comm_mode = st.radio("Communication Interface Link", ["Wired", "Wireless", "MQTT"], index=0)
        sys_mgr.current_comm_mode = comm_mode

        operation_mode = st.radio(
            "Operational Configuration",
            ["Active Monitoring", "Calibration Mode"],
            index=0,
            help="Calibration suppresses popup dialogs and alerts during physical setup.",
        )

    st.markdown("---")

    # ── Connection parameters (varies by comm mode) ────────────────────────────
    with st.container(border=True):
        st.subheader("⚙️ Connection Parameters")

        if comm_mode == "Wired":
            available_ports = [p.device for p in serial.tools.list_ports.comports()]
            if not available_ports:
                available_ports = ["COM3", "COM4", "/dev/ttyUSB0"]

            selected_port = st.selectbox("Select COM Port Interface", available_ports)
            baud = st.selectbox("Hardware Serial Baud Rate", [9600, 115200], index=1)

            if system_armed:
                if (
                    sys_mgr.serial_thread is None
                    or not sys_mgr.serial_thread.is_alive()
                    or sys_mgr.current_port != selected_port
                ):
                    sys_mgr.current_port = selected_port
                    sys_mgr.serial_thread = threading.Thread(
                        target=run_serial_listener,
                        args=(sys_mgr, selected_port, baud),
                        daemon=True,
                    )
                    sys_mgr.serial_thread.start()

        elif comm_mode == "Wireless":
            local_host_ip = get_local_ip()
            st.info(
                f"**Wireless Gateway Config:**\n\n"
                f"Route ESP32 HTTP requests to:\n\n"
                f"`http://{local_host_ip}:8000`\n\n"
                f"Append `?token={WEBHOOK_SECRET}` to every request."
            )

        elif comm_mode == "MQTT":
            default_topic = MQTT_DEFAULT_TOPIC
            st.info(
                f"**MQTT Broker Gateway Config:**\n\n"
                f"Broker Host: `localhost`\n\n"
                f"Port: `1883`\n\n"
                f"Listening Topic: `{default_topic}`"
            )

            if system_armed:
                if (
                    sys_mgr.mqtt_thread is None
                    or not sys_mgr.mqtt_thread.is_alive()
                ):
                    sys_mgr.mqtt_thread = threading.Thread(
                        target=run_mqtt_listener,
                        args=(sys_mgr, default_topic),
                        daemon=True,
                    )
                    sys_mgr.mqtt_thread.start()

    st.markdown("---")

    # ── Heartbeat timeout slider ───────────────────────────────────────────────
    with st.container(border=True):
        st.subheader("🕐 Offline Threshold")
        offline_threshold = st.slider(
            "Heartbeat timeout (seconds)",
            min_value=5,
            max_value=60,
            value=10,
            step=5,
            help="Device is flagged offline if no heartbeat is received within this window.",
        )


# ==============================================================================
# MAIN PAGE HEADER
# ==============================================================================

heartbeat_age = time.time() - sys_mgr.last_heartbeat
is_offline = heartbeat_age > offline_threshold and system_armed

# Clean aesthetic status dot indicators
if system_armed and sys_mgr.intrusion_flag:
    dot_html = '<span class="breach-dot"></span>'
elif system_armed:
    dot_html = '<span class="armed-dot"></span>'
else:
    dot_html = ""

st.markdown(
    f'<h1 style="display:flex;align-items:center;gap:8px;border:none;margin-bottom:0px;padding-bottom:0px;">'
    f'📡 IoT Laser Security Control Console{dot_html}'
    f'</h1>',
    unsafe_allow_html=True,
)
st.caption("Live wired/wireless perimeter monitoring, alerting, and activity history tracking pipeline.")
st.markdown("---")


# ==============================================================================
# INTRUSION POPUP  (Auto-closes when thread state resets)
# ==============================================================================

render_intrusion_popup = register_dialogs(sys_mgr)


# ==============================================================================
# STATUS BANNER & ANALYTICS (Fragment Refresher Scope)
# ==============================================================================

build_status_and_metrics_fragment(
    sys_mgr=sys_mgr,
    system_armed=system_armed,
    operation_mode=operation_mode,
    comm_mode=comm_mode,
    offline_threshold=offline_threshold,
)
st.markdown("---")


# ==============================================================================
# DYNAMIC NAVIGATION TABS
# ==============================================================================

tab_overview, tab_logs = st.tabs(["📊 Live Monitoring", "📜 Activity Ledger"])

# ── TAB 1: Live Monitoring Panel ──────────────────────────────────────────────
with tab_overview:
    col_left, col_right = st.columns([2, 1])

    with col_left:
        with st.container(border=True):
            st.subheader("Real-Time Peripheral Security Mapping")

            if not system_armed:
                st.info("### ⚪ SYSTEM DISARMED\nEnable master power via sidebar panel to listen for incoming stream fields.")
            elif sys_mgr.intrusion_flag:
                st.error("### ⚠️ PERIMETER BREACH DETECTED!\nThe light-dependent resistors register full optical beam obstruction.")
                if operation_mode == "Active Monitoring":
                    play_hardware_sound()
                    render_intrusion_popup()
            else:
                st.success("### 🟢 PERIMETER SECURE\nContinuous hardware alignment tracking loop processing normally.")

    with col_right:
        with st.container(border=True):
            st.subheader("Cloud Transport Checkers")
            st.markdown("API callbacks initialized on active event detection logs:")
            _events_snap_right = sys_mgr.get_events_snapshot()
            _breaches_right = sum(1 for e in _events_snap_right if e["Event Type"] == "INTRUSION DETECTED")
            st.checkbox("Telegram Notification Relay", value=_breaches_right > 0, disabled=True)
            st.checkbox("SMTP Email Security Dispatch",  value=_breaches_right > 0, disabled=True)
            st.checkbox("Twilio Telephony SMS Callback", value=_breaches_right > 0, disabled=True)

    st.markdown("---")

    with st.container(border=True):
        st.subheader("🛠️ Sandbox Simulator Console")
        st.markdown("Trigger virtual hardware interruption packets manually to test application execution states.")

        if st.button("🔴 Fire Test Intrusion Simulation Event", use_container_width=True):
            if system_armed:
                sys_mgr.trigger_intrusion("UI Simulation Engine")
                st.rerun()
            else:
                st.warning("Enable the Master System Power toggle before running simulation events.")


# ── TAB 2: Activity Ledger Panel ──────────────────────────────────────────────
with tab_logs:
    with st.container(border=True):
        st.subheader("Chronological Event Ledger")

        events_snap = sys_mgr.get_events_snapshot()

        if events_snap:
            log_df = pd.DataFrame(events_snap)[::-1].reset_index(drop=True)
            # Pass the currently active theme selection string directly into row styler
            styled = style_log_dataframe(log_df, ui_theme)
            st.dataframe(styled, use_container_width=True, hide_index=True)

            col_dl, col_clr = st.columns([3, 1])
            with col_dl:
                csv_bytes = log_df.to_csv(index=False).encode("utf-8")
                st.download_button(
                    label="📥 Export Ledger to CSV",
                    data=csv_bytes,
                    file_name=f"laser_security_log_{datetime.now().strftime('%Y%m%d_%H%M%S')}.csv",
                    mime="text/csv",
                    use_container_width=True,
                )
            with col_clr:
                if st.button("🗑️ Clear Log", use_container_width=True):
                    sys_mgr.clear_log()
                    st.rerun()
        else:
            st.info("No network infrastructure events recorded yet.")

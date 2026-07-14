# ==============================================================================
# ui/dialogs.py — Streamlit Modal Dialogs
# ==============================================================================
# Defines the @st.dialog-decorated functions used throughout the dashboard.
# Dialog text, button labels, and session-state keys are identical to the
# original mqtt_dash.py.
# ==============================================================================

import streamlit as st

from core.manager import IoTBackgroundManager


def register_dialogs(sys_mgr: IoTBackgroundManager) -> None:
    """
    Define and expose all modal dialog functions for the current page render.

    In the original code the dialog function was defined at module scope and
    directly closed over `sys_mgr`.  This factory function replicates that
    closure by defining the inner dialog function here and calling it
    immediately when the condition warrants it.

    Returns the ``render_intrusion_popup`` callable so app.py can invoke it
    under the same condition as the original.
    """
    @st.dialog("🚨 SECURITY BREACH ALERT")
    def render_intrusion_popup():
        st.markdown("### **CRITICAL WARNING:** The Laser Security Tripwire has been broken!")
        st.error("Physical indicators (Buzzer & LEDs) are signalling active perimeter violations.")
        st.markdown("---")
        if st.button("✅ Clear Alarm & Reset System Status", use_container_width=True):
            sys_mgr.intrusion_flag = False
            st.session_state.last_known_intrusion = False
            sys_mgr.log_event("Alarm Manually Dismissed", "User Interface", "SECURE")
            st.rerun()

    return render_intrusion_popup

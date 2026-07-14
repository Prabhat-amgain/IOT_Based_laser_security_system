# ==============================================================================
# utils/common.py — Cross-Cutting Application Utilities
# ==============================================================================
# Houses the @st.cache_resource factory that wires all backend services
# together and guarantees a single manager instance across Streamlit re-runs.
# Behaviour is identical to the original mqtt_dash.py.
# ==============================================================================

import streamlit as st

from core.manager import IoTBackgroundManager
from communication.http_gateway import start_http_gateway


@st.cache_resource
def initialize_system_backend() -> IoTBackgroundManager:
    """
    Spawn backend services once across all Streamlit application lifecycles.

    Uses @st.cache_resource so that the manager and HTTP server thread are
    created exactly once, even when Streamlit re-runs the script on every
    browser interaction.

    Returns:
        The singleton IoTBackgroundManager instance.
    """
    manager = IoTBackgroundManager()
    start_http_gateway()
    return manager

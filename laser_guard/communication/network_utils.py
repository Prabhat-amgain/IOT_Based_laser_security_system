# ==============================================================================
# communication/network_utils.py — Network Utility Helpers
# ==============================================================================
# Lightweight socket helpers shared across communication modules.
# Logic is identical to the original mqtt_dash.py implementation.
# ==============================================================================

import socket


def get_local_ip() -> str:
    """
    Return the current local Wi-Fi adapter IP address.

    Uses a UDP trick (no data is sent) to discover which interface the OS would
    route traffic toward 8.8.8.8 on.  Falls back to loopback on any error.
    """
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return "127.0.0.1"

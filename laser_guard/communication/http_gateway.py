# ==============================================================================
# communication/http_gateway.py — Native HTTP Gateway for ESP32 Webhooks
# ==============================================================================
# Houses the BaseHTTPRequestHandler subclass that receives GET requests from
# ESP32 devices over Wi-Fi, and the helper that launches the server thread.
# All routing, auth, and response logic are identical to the original.
# ==============================================================================

import secrets
import urllib.parse
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import core.state as shared_state
from config import WEBHOOK_SECRET, HTTP_GATEWAY_HOST, HTTP_GATEWAY_PORT


class IoTGatewayHandler(BaseHTTPRequestHandler):
    """Lightweight native HTTP server handler for ESP32 wireless webhooks."""

    def log_message(self, format, *args):
        """Suppress default per-request console noise."""
        return

    def _check_secret(self, query_string: str) -> bool:
        """Return True only when the request carries the correct shared token."""
        params = urllib.parse.parse_qs(query_string)
        token = params.get("token", [""])[0]
        return secrets.compare_digest(token, WEBHOOK_SECRET)

    def do_GET(self):
        """
        Handle incoming GET requests from ESP32 sensors.

        Routes:
            /intrusion — fires an intrusion event on the manager
            /ping      — registers a heartbeat pulse on the manager
            <other>    — returns HTTP 404

        All routes require a valid ?token= query parameter; missing or wrong
        tokens receive HTTP 401.
        """
        parsed_url = urllib.parse.urlparse(self.path)

        # Shared-secret auth — reject unauthenticated callers with 401
        if not self._check_secret(parsed_url.query):
            self.send_response(401)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(b'{"error": "unauthorized"}')
            return

        if parsed_url.path == "/intrusion":
            if (
                shared_state.SYS_MGR_SHARED
                and shared_state.SYS_MGR_SHARED.running
                and shared_state.SYS_MGR_SHARED.current_comm_mode == "Wireless"
            ):
                shared_state.SYS_MGR_SHARED.trigger_intrusion("Wireless (Wi-Fi)")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(b'{"status": "processed"}')

        elif parsed_url.path == "/ping":
            if (
                shared_state.SYS_MGR_SHARED
                and shared_state.SYS_MGR_SHARED.running
                and shared_state.SYS_MGR_SHARED.current_comm_mode == "Wireless"
            ):
                shared_state.SYS_MGR_SHARED.register_heartbeat("Wireless (Wi-Fi)")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(b'{"status": "processed"}')

        else:
            self.send_response(404)
            self.end_headers()


def start_http_gateway() -> None:
    """
    Start the ThreadingHTTPServer in a daemon thread.

    Binds to HTTP_GATEWAY_HOST:HTTP_GATEWAY_PORT.  Any startup exception is
    silently swallowed, matching the original behaviour.
    """
    def _serve():
        try:
            server = ThreadingHTTPServer(
                (HTTP_GATEWAY_HOST, HTTP_GATEWAY_PORT), IoTGatewayHandler
            )
            server.serve_forever()
        except Exception:
            pass

    threading.Thread(target=_serve, daemon=True).start()

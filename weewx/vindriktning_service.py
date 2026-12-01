"""
WeeWX Service for IKEA E2104 VINDRIKTNING (ESP32-C3) Air Quality Sensor.

Listens on a lightweight HTTP JSON endpoint (default: 0.0.0.0:8088/api/v1/airquality)
and injects `pm2_5` (ug/m^3) into WeeWX LOOP packets and ARCHIVE records.

Compatible with WeeWX 4.x and 5.x.
"""

import hmac
import json
import logging
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

import weewx
from weewx.engine import StdService

log = logging.getLogger(__name__)


class _ThreadingHTTPServer(HTTPServer):
    allow_reuse_address = True
    daemon_threads = True


class VindriktningService(StdService):
    """WeeWX StdService receiving PM2.5 data pushed from ESP32-C3."""

    def __init__(self, engine, config_dict):
        super().__init__(engine, config_dict)

        svc_cfg = config_dict.get("Vindriktning", {})
        self.bind_address = svc_cfg.get("bind_address", "0.0.0.0")
        self.port = int(svc_cfg.get("port", 8088))
        self.api_path = svc_cfg.get("api_path", "/api/v1/airquality")
        self.api_token = svc_cfg.get("api_token", "").strip()
        self.stale_timeout = int(svc_cfg.get("stale_timeout", 300))

        self._lock = threading.Lock()
        self._latest_pm25 = None
        self._latest_timestamp = 0.0

        self._server = None
        if isinstance(engine, weewx.engine.DummyEngine):
            log.info("VindriktningService running under DummyEngine; skipping HTTP listener.")
            return

        try:
            self._server = self._start_http_server()
        except OSError as exc:
            log.warning("VindriktningService could not bind %s:%d (%s)", self.bind_address, self.port, exc)
            return

        self.bind(weewx.NEW_LOOP_PACKET, self._on_new_loop_packet)
        self.bind(weewx.NEW_ARCHIVE_RECORD, self._on_new_archive_record)
        log.info(
            "VindriktningService listening on http://%s:%d%s (token_auth=%s, stale_timeout=%ds)",
            self.bind_address,
            self.port,
            self.api_path,
            bool(self.api_token),
            self.stale_timeout,
        )

    def _start_http_server(self):
        service = self

        class RequestHandler(BaseHTTPRequestHandler):
            def log_message(self, fmt, *args):
                log.debug("Vindriktning HTTP: " + fmt, *args)

            def _send_json(self, status_code, payload):
                body = json.dumps(payload).encode("utf-8")
                self.send_response(status_code)
                self.send_header("Content-Type", "application/json; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def do_GET(self):
                if self.path == "/health":
                    val, ts = service.get_latest()
                    self._send_json(
                        200,
                        {
                            "ok": True,
                            "pm2_5": val,
                            "age_sec": round(time.time() - ts, 1) if ts else None,
                        },
                    )
                    return
                self._send_json(404, {"ok": False, "error": "not found"})

            def do_POST(self):
                if self.path != service.api_path:
                    self._send_json(404, {"ok": False, "error": "not found"})
                    return

                if service.api_token:
                    auth_header = self.headers.get("Authorization", "")
                    expected = f"Bearer {service.api_token}"
                    if not hmac.compare_digest(auth_header, expected):
                        log.warning("Vindriktning unauthorized push from %s", self.client_address[0])
                        self._send_json(401, {"ok": False, "error": "unauthorized"})
                        return

                try:
                    content_length = int(self.headers.get("Content-Length", "0"))
                except ValueError:
                    self._send_json(400, {"ok": False, "error": "invalid content-length"})
                    return

                if content_length <= 0 or content_length > 2048:
                    self._send_json(400, {"ok": False, "error": "invalid payload size"})
                    return

                raw = self.rfile.read(content_length)
                try:
                    data = json.loads(raw.decode("utf-8"))
                except Exception:
                    self._send_json(400, {"ok": False, "error": "invalid json"})
                    return

                if "pm2_5" not in data:
                    self._send_json(400, {"ok": False, "error": "missing pm2_5"})
                    return

                try:
                    pm25 = float(data["pm2_5"])
                except (TypeError, ValueError):
                    self._send_json(400, {"ok": False, "error": "invalid pm2_5"})
                    return

                if pm25 < 0.0 or pm25 > 2000.0:
                    self._send_json(400, {"ok": False, "error": "pm2_5 out of range"})
                    return

                service.update_reading(pm25)
                log.info(
                    "Vindriktning received pm2_5=%.1f ug/m^3 from %s",
                    pm25,
                    self.client_address[0],
                )
                self._send_json(200, {"ok": True, "pm2_5": pm25})

        server = _ThreadingHTTPServer((self.bind_address, self.port), RequestHandler)
        thread = threading.Thread(
            target=server.serve_forever,
            name="VindriktningHTTPThread",
            daemon=True,
        )
        thread.start()
        return server

    def update_reading(self, pm25):
        with self._lock:
            self._latest_pm25 = pm25
            self._latest_timestamp = time.time()

    def get_latest(self):
        with self._lock:
            if self._latest_pm25 is None:
                return None, 0.0
            if (time.time() - self._latest_timestamp) > self.stale_timeout:
                return None, self._latest_timestamp
            return self._latest_pm25, self._latest_timestamp

    def _inject(self, packet):
        pm25, _ = self.get_latest()
        if pm25 is not None:
            packet["pm2_5"] = pm25

    def _on_new_loop_packet(self, event):
        self._inject(event.packet)

    def _on_new_archive_record(self, event):
        self._inject(event.record)

    def shutDown(self):
        if self._server:
            log.info("Shutting down VindriktningService HTTP server")
            self._server.shutdown()
            self._server.server_close()
            self._server = None

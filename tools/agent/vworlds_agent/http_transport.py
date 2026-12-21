"""Stateless Streamable HTTP transport for the V-Worlds MCP server (stdlib only).

Endpoints:
  GET  /health  -> 200 JSON liveness check (no auth required)
  POST /mcp     -> JSON-RPC 2.0 request/batch handled by Server

Security defaults:
  - Binds 127.0.0.1 unless --host is explicitly set.
  - Non-loopback bind or --public-host requires a bearer token (--http-token or
    VWORLDS_HTTP_TOKEN).
  - Host and Origin headers are checked against localhost / loopback / public_host.
  - --http-tools safe (default) exposes read-only & presence tools; tools and arguments
    that open or write files on this computer need --http-tools all.
"""
from __future__ import annotations

import hmac
import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Optional
from urllib.parse import urlparse

from .server import Server

LOOPBACK_HOSTS = {"127.0.0.1", "localhost", "::1"}
DISK_WRITE_TOOLS = {
    "vworlds_make_xmesh",
    "vworlds_make_avatar",
    "vworlds_build_world",
    "vworlds_save_world",
}


# Arguments that make an otherwise harmless tool open or write a file here.
FILE_ARGUMENTS = {
    "vworlds_map": {"save_to"},
    "vworlds_connect": {"local_file", "bootstrap"},
}


def _without(tool, names):
    schema = tool["inputSchema"]
    kept = {k: v for k, v in schema["properties"].items() if k not in names}
    return {**tool, "inputSchema": {**schema, "properties": kept}}


def filter_tools(tools, mode: str = "safe"):
    m = str(mode).lower()
    if m == "all":
        return list(tools)
    if m == "read-only":
        kept = [t for t in tools if (t.get("annotations") or {}).get("readOnlyHint")]
    else:   # "safe": presence + inspection
        kept = [t for t in tools if t["name"] not in DISK_WRITE_TOOLS]
    return [_without(t, FILE_ARGUMENTS.get(t["name"], ())) for t in kept]


def _host_only(header_val: str) -> str:
    if not header_val:
        return ""
    if "://" in header_val:
        return (urlparse(header_val).hostname or "").lower()
    raw = header_val.strip().lower()
    if raw.startswith("["):
        end = raw.find("]")
        return raw[1:end] if end > 0 else raw
    return raw.split(":")[0]


def make_http_server(
    mcp_server: Server,
    host: str = "127.0.0.1",
    port: int = 8767,
    token: Optional[str] = None,
    public_host: Optional[str] = None,
) -> ThreadingHTTPServer:
    host_l = str(host).strip().lower()
    pub_l = _host_only(public_host or "")
    if (host_l not in LOOPBACK_HOSTS or pub_l) and not token:
        raise ValueError(
            "Refusing to bind non-loopback or --public-host without an HTTP bearer token "
            "(--http-token or VWORLDS_HTTP_TOKEN)."
        )
    allowed_hosts = set(LOOPBACK_HOSTS)
    if host_l and host_l not in ("0.0.0.0", "::"):
        allowed_hosts.add(host_l)
    if pub_l:
        allowed_hosts.add(pub_l)

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            return

        def _send_json(self, status: int, payload) -> None:
            body = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def _check_headers(self) -> bool:
            req_host = _host_only(self.headers.get("Host", ""))
            if req_host and req_host not in allowed_hosts:
                self._send_json(403, {"error": f"Host {req_host!r} not allowed"})
                return False
            origin = self.headers.get("Origin")
            if origin:
                orig_host = _host_only(origin)
                if orig_host not in allowed_hosts:
                    self._send_json(403, {"error": f"Origin {orig_host!r} not allowed"})
                    return False
            return True

        def _check_auth(self) -> bool:
            if not token:
                return True
            auth = self.headers.get("Authorization", "")
            prefix = "Bearer "
            if not auth.startswith(prefix) or not hmac.compare_digest(auth[len(prefix):], token):
                self.send_response(401)
                self.send_header("WWW-Authenticate", "Bearer")
                self.send_header("Content-Type", "application/json; charset=utf-8")
                body = b'{"error":"unauthorized"}'
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return False
            return True

        def do_GET(self):
            if not self._check_headers():
                return
            path = urlparse(self.path).path
            if path == "/health":
                self._send_json(200, {
                    "ok": True,
                    "server": mcp_server.name,
                    "version": mcp_server.version,
                    "tools": len(mcp_server.tools),
                })
                return
            self._send_json(404, {"error": "not found"})

        def do_POST(self):
            if not self._check_headers() or not self._check_auth():
                return
            path = urlparse(self.path).path
            if path != "/mcp":
                self._send_json(404, {"error": "not found"})
                return
            try:
                length = int(self.headers.get("Content-Length", "0"))
            except ValueError:
                self._send_json(400, {"error": "invalid Content-Length"})
                return
            if length <= 0 or length > 8 * 1024 * 1024:
                self._send_json(400, {"error": "invalid request body size"})
                return
            raw = self.rfile.read(length)
            try:
                msg = json.loads(raw)
            except ValueError:
                self._send_json(400, {"jsonrpc": "2.0", "id": None,
                                      "error": {"code": -32700, "message": "invalid JSON"}})
                return
            proto = self.headers.get("MCP-Protocol-Version")
            if isinstance(msg, list):
                replies = [r for r in (mcp_server.handle(m, protocol=proto) for m in msg) if r is not None]
                self._send_json(200, replies)
                return
            reply = mcp_server.handle(msg, protocol=proto)
            if reply is None:
                self.send_response(202)
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            self._send_json(200, reply)

    return ThreadingHTTPServer((host, int(port)), Handler)

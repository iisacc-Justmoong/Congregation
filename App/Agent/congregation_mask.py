"""Python and MCP access to an isolated Congregation mask-editing session.

The native worker owns the document and undo history. It never controls an
already open GUI document, and it writes an output only after an explicit save.
"""

from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path
import subprocess
import sys


def _default_executable() -> Path:
    """Locate the app executable beside this module in an installed bundle."""
    configured = os.environ.get("CONGREGATION_AGENT_EXECUTABLE")
    if configured:
        return Path(configured)
    directory = Path(__file__).resolve().parent
    candidates = (directory.parent / "MacOS" / "Congregation",
                  directory.parent / ("Congregation.exe" if os.name == "nt" else "Congregation"))
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError("Set CONGREGATION_AGENT_EXECUTABLE to the Congregation executable")


class MaskSession:
    """A single-owner native document session with explicit save and undo.

    ``command`` is an injectable worker command for tests or custom hosts.
    Otherwise the installed application is started in headless agent mode.
    """

    def __init__(self, executable=None, *, command=None, temporary_root=None):
        """Start an isolated native worker, optionally using an injected command."""
        if command is None:
            command = [os.fspath(executable or _default_executable()), "--mask-agent"]
            if temporary_root is not None:
                command += ["--mask-agent-root", os.fspath(temporary_root)]
        self._process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                         text=True, encoding="utf-8", bufsize=1)

    def call(self, method, **params):
        """Call one native method and return its current session state."""
        if self._process is None or self._process.poll() is not None:
            raise RuntimeError("The mask agent is closed")
        request = json.dumps({"method": method, "params": params}, ensure_ascii=False, allow_nan=False)
        self._process.stdin.write(request + "\n")
        self._process.stdin.flush()
        line = self._process.stdout.readline()
        if not line:
            raise RuntimeError("The mask agent stopped without a response")
        response = json.loads(line)
        if response.get("ok") is not True:
            raise RuntimeError(response.get("error", "The mask operation failed"))
        return response["result"]

    def open(self, path):
        """Open a native document in the isolated session."""
        return self.call("open", path=os.fspath(path))

    def select_layer(self, layer_id):
        """Select layer content by its document identity."""
        return self.call("select_layer", layer_id=layer_id)

    def select_layer_mask(self, layer_id):
        """Select an existing raster mask for subsequent painting."""
        return self.call("select_layer_mask", layer_id=layer_id)

    def create_layer_mask(self, frame=0):
        """Create or select the current layer's raster mask."""
        return self.call("create_layer_mask", frame=frame)

    def remove_layer_mask(self):
        """Remove the selected layer's raster mask as an undoable edit."""
        return self.call("remove_layer_mask")

    def set_clipping_mask(self, enabled):
        """Set the selected layer's clipping state explicitly."""
        return self.call("set_clipping_mask", enabled=enabled)

    def select_rectangle(self, x1, y1, x2, y2):
        """Replace the current pixel selection with a document-space rectangle."""
        return self.call("select_rectangle", x1=x1, y1=y1, x2=x2, y2=y2)

    def paint_layer_mask(self, x1, y1, x2, y2, *, size, argb):
        """Paint one undoable mask stroke in document coordinates."""
        return self.call("paint_layer_mask", x1=x1, y1=y1, x2=x2, y2=y2, size=size, argb=argb)

    def undo(self):
        """Undo the most recent session edit."""
        return self.call("undo")

    def redo(self):
        """Redo the next session edit."""
        return self.call("redo")

    def state(self):
        """Inspect the selected layer, mask, clipping and history availability."""
        return self.call("state")

    def save(self, path):
        """Explicitly save the session, rejecting changes to its original file."""
        return self.call("save", path=os.fspath(path))

    def close(self):
        """Close the worker and release its temporary document."""
        process, self._process = self._process, None
        if process is None:
            return
        if process.stdin:
            process.stdin.close()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.terminate()
            process.wait(timeout=5)
        if process.stdout:
            process.stdout.close()

    def __enter__(self):
        """Keep the worker alive for the enclosing context."""
        return self

    def __exit__(self, *_):
        """Release the isolated worker after the context exits."""
        self.close()


def _schema(properties=None, required=()):
    """Describe an MCP tool's exact input object."""
    return {"type": "object", "properties": properties or {}, "required": list(required),
            "additionalProperties": False}


_NUMBER = {"type": "number"}
_STRING = {"type": "string", "minLength": 1}
_COORDS = {name: _NUMBER for name in ("x1", "y1", "x2", "y2")}
_TOOLS = {
    "open": ("Open a document in an isolated session.", _schema({"path": _STRING}, ("path",))),
    "select_layer": ("Select layer content.", _schema({"layer_id": _STRING}, ("layer_id",))),
    "select_layer_mask": ("Select a raster mask for painting.", _schema({"layer_id": _STRING}, ("layer_id",))),
    "create_layer_mask": ("Create or select a raster mask.", _schema({"frame": {"type": "integer", "minimum": 0}})),
    "remove_layer_mask": ("Remove the selected layer's raster mask.", _schema()),
    "set_clipping_mask": ("Set clipping against the lower base.", _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "select_rectangle": ("Replace the pixel selection with a rectangle.", _schema(_COORDS, _COORDS)),
    "paint_layer_mask": ("Paint one mask stroke.", _schema({**_COORDS, "size": {"type": "number", "exclusiveMinimum": 0},
                                                               "argb": {"type": "integer", "minimum": 0, "maximum": 0xFFFFFFFF}},
                                                              (*_COORDS, "size", "argb"))),
    "undo": ("Undo one session edit.", _schema()),
    "redo": ("Redo one session edit.", _schema()),
    "save": ("Explicitly save the session to a file.", _schema({"path": _STRING}, ("path",))),
    "state": ("Inspect the current mask and clipping state.", _schema()),
}


def _validate_tool(name, arguments):
    """Validate the small published schema before forwarding a tool call."""
    if name not in _TOOLS or not isinstance(arguments, dict):
        raise ValueError("Unknown tool or invalid arguments")
    schema = _TOOLS[name][1]
    properties = schema["properties"]
    if set(arguments) - set(properties) or set(schema["required"]) - set(arguments):
        raise ValueError("Tool arguments do not match the declared schema")
    for key, value in arguments.items():
        rule = properties[key]
        kind = rule["type"]
        valid = ((kind == "string" and isinstance(value, str) and len(value) >= rule.get("minLength", 0)) or
                 (kind == "boolean" and isinstance(value, bool)) or
                 (kind == "integer" and isinstance(value, int) and not isinstance(value, bool)) or
                 (kind == "number" and isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)))
        if not valid:
            raise ValueError("Invalid argument: " + key)
        if "minimum" in rule and value < rule["minimum"]:
            raise ValueError("Argument is below its minimum: " + key)
        if "maximum" in rule and value > rule["maximum"]:
            raise ValueError("Argument exceeds its maximum: " + key)
        if "exclusiveMinimum" in rule and value <= rule["exclusiveMinimum"]:
            raise ValueError("Argument must exceed its minimum: " + key)


def serve_mcp(session, input_stream, output_stream):
    """Serve the MCP handshake and mask tools over newline-delimited JSON-RPC."""
    initialized = False
    for line in input_stream:
        try:
            if len(line.encode("utf-8")) > 1024 * 1024:
                raise ValueError("Request exceeds the input limit")
            request = json.loads(line)
            if not isinstance(request, dict) or request.get("jsonrpc") != "2.0":
                raise ValueError("Invalid JSON-RPC request")
            method, request_id = request.get("method"), request.get("id")
            if "id" not in request:
                continue
            if not isinstance(request_id, (str, int, type(None))) or isinstance(request_id, bool):
                raise ValueError("Invalid request id")
            params = request.get("params", {})
            if not isinstance(params, dict):
                raise ValueError("Invalid request parameters")
            if method == "initialize":
                if initialized:
                    raise ValueError("Session is already initialized")
                offered = params.get("protocolVersion")
                version = offered if offered in ("2025-11-25", "2025-06-18", "2025-03-26") else "2025-11-25"
                result = {"protocolVersion": version, "capabilities": {"tools": {}},
                          "serverInfo": {"name": "Congregation mask session", "version": "1.0"}}
                initialized = True
            elif not initialized:
                response = {"jsonrpc": "2.0", "id": request_id,
                            "error": {"code": -32002, "message": "Server is not initialized"}}
                output_stream.write(json.dumps(response, ensure_ascii=False) + "\n")
                output_stream.flush()
                continue
            elif method == "ping":
                result = {}
            elif method == "tools/list":
                result = {"tools": [{"name": name, "description": description, "inputSchema": schema}
                                    for name, (description, schema) in _TOOLS.items()]}
            elif method == "tools/call":
                name, arguments = params.get("name"), params.get("arguments", {})
                try:
                    _validate_tool(name, arguments)
                    value = session.call(name, **arguments)
                    result = {"content": [{"type": "text", "text": json.dumps(value, ensure_ascii=False)}], "isError": False}
                except (RuntimeError, ValueError, TypeError, OverflowError) as error:
                    result = {"content": [{"type": "text", "text": str(error)}], "isError": True}
            else:
                response = {"jsonrpc": "2.0", "id": request_id,
                            "error": {"code": -32601, "message": "Method not found"}}
                output_stream.write(json.dumps(response, ensure_ascii=False) + "\n")
                output_stream.flush()
                continue
            response = {"jsonrpc": "2.0", "id": request_id, "result": result}
        except (ValueError, TypeError, OverflowError) as error:
            response = {"jsonrpc": "2.0", "id": None, "error": {"code": -32600, "message": str(error)}}
        output_stream.write(json.dumps(response, ensure_ascii=False) + "\n")
        output_stream.flush()


def main():
    """Start the MCP adapter using the bundled or explicitly selected executable."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mcp", action="store_true", required=True)
    parser.add_argument("--executable", type=Path)
    parser.add_argument("--temporary-root", type=Path)
    args = parser.parse_args()
    with MaskSession(args.executable, temporary_root=args.temporary_root) as session:
        serve_mcp(session, sys.stdin, sys.stdout)


if __name__ == "__main__":
    main()

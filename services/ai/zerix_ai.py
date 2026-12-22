"""Local Zerix tools and provider-specific function-call adapters. Python 3.9+."""

import json
import math
import os
from pathlib import Path
import re
import subprocess


class ZerixError(RuntimeError):
    """The operation did not return a confirmed result."""


def _unique(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("Duplicate JSON key")
        result[key] = value
    return result


def _object(text):
    try:
        value = json.loads(text, object_pairs_hook=_unique)
        if isinstance(value, dict):
            return value
    except (ValueError, RecursionError, TypeError):
        pass
    raise ZerixError("Expected one JSON object with unique field names.")


def _encode(value):
    try:
        return json.dumps(value, allow_nan=False, separators=(",", ":"))
    except (ValueError, RecursionError, TypeError) as exc:
        raise ZerixError("Use JSON data with finite numbers.") from exc


class Zerix:
    """Bind the host's workspace, trusted executables and permissions once.

    Supply only a tool name and its arguments from a model. Each call runs
    through the same native validator, CAD kernel and output policy as MCP.
    For a live assembly, pass the desktop session ID as live= in the host.
    Keep the ID and the agent's command line private.
    """

    FORMATS = ("native", "responses", "chat", "anthropic", "gemini")

    def __init__(self, workspace, *, agent=None, blender=None, freecad=None,
                 live=None, read_only=False, only=None, timeout=360):
        if agent is None:
            agent = Path(__file__).resolve().parents[2] / (
                "zerix-agent.exe" if os.name == "nt" else "zerix-agent")
        root = Path(workspace).resolve(strict=True)
        if not root.is_dir():
            raise ValueError("Select an existing project directory.")
        if not math.isfinite(timeout) or timeout <= 0:
            raise ValueError("Choose a positive timeout in seconds.")
        command = [str(Path(agent).resolve(strict=True)), "--workspace", str(root)]
        for option, path in (("--blender", blender), ("--freecad", freecad)):
            if path is not None:
                command.extend([option, str(Path(path).resolve(strict=True))])
        if live is not None:
            if not isinstance(live, str) or not re.fullmatch(r"[a-f0-9]{32}", live):
                raise ValueError("Copy the session ID from Zerix's Live session window.")
            command.extend(["--live", live])
        self._live = live
        if read_only:
            command.append("--read-only")
        self._command = tuple(command)
        self._timeout = timeout
        self._catalog = {}
        tools = self._run("tools").get("tools")
        if not isinstance(tools, list):
            raise ZerixError("Missing native tool catalog.")
        for item in tools:
            if (not isinstance(item, dict) or not isinstance(item.get("name"), str)
                    or not re.fullmatch(r"zerix_[a-z0-9_]+", item["name"])
                    or not isinstance(item.get("inputSchema"), dict)
                    or not isinstance(item.get("description"), str)
                    or item["name"] in self._catalog):
                raise ZerixError("Invalid native tool definition.")
            self._catalog[item["name"]] = item
        if only is not None:
            selected = set(only)
            if selected.difference(self._catalog):
                raise ZerixError("Requested tool unavailable with these permissions.")
            self._catalog = {k: v for k, v in self._catalog.items() if k in selected}

    def _run(self, *args, data=b""):
        try:
            proc = subprocess.run([*self._command, *args], input=data, capture_output=True,
                                  timeout=self._timeout, shell=False)
        except subprocess.TimeoutExpired:
            # TimeoutExpired includes the full command line in its message.
            check = "workspace and live state" if self._live else "workspace"
            raise ZerixError(f"Timeout. Check the {check} before retrying.") from None
        except OSError as exc:
            raise ZerixError("Could not start the configured Zerix agent.") from exc
        reply = _object(proc.stdout)
        # A local project field or diagnostic could contain the ID. Do not
        # forward that result to a provider, including through dispatch errors.
        if self._live and self._live in _encode(reply):
            raise ZerixError("The reply contains the private live session ID.")
        if proc.returncode or reply.get("ok") is not True:
            reason = reply.get("error")
            raise ZerixError(reason if isinstance(reason, str) else "Agent reported failure.")
        return reply

    def tools(self, provider="native"):
        """Return the tools field for the chosen API, in JSON wire format."""
        if provider not in self.FORMATS:
            raise ValueError("Unsupported tool format.")
        tools = json.loads(_encode(list(self._catalog.values())))
        if provider == "native":
            return tools
        definitions = []
        for tool in tools:
            base = {"name": tool["name"], "description": tool["description"]}
            schema = tool["inputSchema"]
            if provider == "anthropic":
                definitions.append({**base, "input_schema": schema})
            elif provider == "gemini":
                definitions.append({**base, "parametersJsonSchema": schema})
            else:
                # The native schemas intentionally allow omitted optional fields.
                function = {**base, "parameters": schema, "strict": False}
                definitions.append({"type": "function", **function} if provider == "responses"
                                   else {"type": "function", "function": function})
        return [{"functionDeclarations": definitions}] if provider == "gemini" else definitions

    def call(self, name, arguments=None):
        """Invoke a discovered tool. A failed operation raises ZerixError."""
        if not isinstance(name, str) or name not in self._catalog:
            raise ZerixError("Tool unavailable with these permissions.")
        if arguments is None:
            arguments = {}
        if not isinstance(arguments, dict):
            raise ZerixError("Tool arguments must be a JSON object.")
        return self._run("call", name, data=_encode(arguments).encode("utf-8"))

    def dispatch(self, provider, item):
        """Run one complete, approved function call and return its result item.

        Input and output are plain dictionaries. A malformed envelope raises
        ValueError. Rejected calls and CAD errors produce a tool error reply.
        """
        if not isinstance(item, dict):
            raise ValueError("Pass a finished tool call as a dictionary.")
        if provider == "responses" and item.get("type") == "function_call":
            call, key = item, item.get("call_id")
        elif provider == "chat" and item.get("type") == "function":
            call, key = item.get("function"), item.get("id")
        elif provider == "anthropic" and item.get("type") == "tool_use":
            call, key = item, item.get("id")
        elif provider == "gemini" and isinstance(item.get("functionCall"), dict):
            call = item["functionCall"]
            key = call.get("id")
        else:
            raise ValueError("Unexpected provider or call type.")
        if not isinstance(call, dict) or not isinstance(call.get("name"), str):
            raise ValueError("Missing function name.")
        if (provider != "gemini" or key is not None) and (not isinstance(key, str) or not key):
            raise ValueError("Missing function call ID.")
        try:
            if provider in ("responses", "chat"):
                args = _object(call.get("arguments"))
            else:
                args = call.get("input" if provider == "anthropic" else "args", {})
            if not isinstance(args, dict):
                raise ZerixError("Tool arguments must be a JSON object.")
            result = self.call(call["name"], args)
        except ZerixError as exc:
            result = {"ok": False, "error": str(exc)}
        if provider == "responses":
            return {"type": "function_call_output", "call_id": key, "output": _encode(result)}
        if provider == "chat":
            return {"role": "tool", "tool_call_id": key, "content": _encode(result)}
        if provider == "anthropic":
            return {"type": "tool_result", "tool_use_id": key,
                    "is_error": not result["ok"], "content": _encode(result)}
        response = {"name": call["name"], "response": result}
        if key is not None:
            response["id"] = key
        return {"functionResponse": response}

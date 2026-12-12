#!/usr/bin/env python3
"""Publish Hermes lifecycle events to the ESP32 display over MQTT.

The script intentionally uses only the Python standard library. Hermes shell
hooks send one JSON object on stdin; publishing failures are best effort and
must never stop an agent turn.
"""

from __future__ import annotations

import argparse
import json
import logging
import os
import socket
import struct
import sys
from dataclasses import dataclass
from typing import Any


LOG = logging.getLogger("esp32_emotion_hook")
# Set AI_DISPLAY_MQTT_HOST in the deployment environment. Loopback is only a
# safe fallback for local testing and is not the broker default for production.
DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 1883
DEFAULT_PREFIX = "ai_display/eyes01"
DEFAULT_TIMEOUT = 1.5


@dataclass(frozen=True)
class Settings:
    host: str
    port: int
    username: str
    password: str
    prefix: str
    timeout: float

    @classmethod
    def from_env(cls) -> "Settings":
        return cls(
            host=os.getenv("AI_DISPLAY_MQTT_HOST", DEFAULT_HOST),
            port=int(os.getenv("AI_DISPLAY_MQTT_PORT", str(DEFAULT_PORT))),
            username=os.getenv("AI_DISPLAY_MQTT_USERNAME", ""),
            password=os.getenv("AI_DISPLAY_MQTT_PASSWORD", ""),
            prefix=os.getenv("AI_DISPLAY_MQTT_PREFIX", DEFAULT_PREFIX).strip("/"),
            timeout=float(os.getenv("AI_DISPLAY_MQTT_TIMEOUT", str(DEFAULT_TIMEOUT))),
        )


def _encode_string(value: str) -> bytes:
    raw = value.encode("utf-8")
    if len(raw) > 0xFFFF:
        raise ValueError("MQTT string is too long")
    return struct.pack("!H", len(raw)) + raw


def _remaining_length(value: int) -> bytes:
    output = bytearray()
    while True:
        digit = value % 128
        value //= 128
        if value:
            digit |= 0x80
        output.append(digit)
        if not value:
            return bytes(output)


def _read_exact(sock: socket.socket, size: int) -> bytes:
    chunks = bytearray()
    while len(chunks) < size:
        chunk = sock.recv(size - len(chunks))
        if not chunk:
            raise ConnectionError("MQTT broker closed the connection")
        chunks.extend(chunk)
    return bytes(chunks)


class MqttPublisher:
    """Small MQTT 3.1.1 QoS 0 publisher for one short-lived hook call."""

    def __init__(self, settings: Settings) -> None:
        self.settings = settings
        self.sock: socket.socket | None = None

    def __enter__(self) -> "MqttPublisher":
        sock = socket.create_connection(
            (self.settings.host, self.settings.port), self.settings.timeout
        )
        sock.settimeout(self.settings.timeout)
        flags = 0x02  # clean session
        payload = _encode_string("hermes-esp32-emotion-hook")
        if self.settings.username:
            flags |= 0x80
            payload += _encode_string(self.settings.username)
            if self.settings.password:
                flags |= 0x40
                payload += _encode_string(self.settings.password)
        variable = _encode_string("MQTT") + bytes((4, flags)) + struct.pack("!H", 5)
        packet = bytes((0x10,)) + _remaining_length(len(variable) + len(payload))
        sock.sendall(packet + variable + payload)
        header = _read_exact(sock, 1)[0]
        connack = _read_exact(sock, 3)
        if header != 0x20 or connack[0] != 2 or connack[2] != 0:
            raise ConnectionError("MQTT CONNECT was rejected")
        self.sock = sock
        return self

    def publish(self, topic: str, value: str) -> None:
        if self.sock is None:
            raise RuntimeError("MQTT publisher is not connected")
        payload = _encode_string(topic) + value.encode("utf-8")
        packet = bytes((0x30,)) + _remaining_length(len(payload)) + payload
        self.sock.sendall(packet)

    def __exit__(self, *_: object) -> None:
        if self.sock is not None:
            try:
                self.sock.sendall(b"\xe0\x00")
            except OSError:
                pass
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None


# The event names are Hermes v1.0.0 VALID_HOOKS. Keep this mapping deliberately
# small: high-frequency transform/stream events would restart animations.
EVENTS: dict[str, tuple[str, str, int]] = {
    "pre_llm_call": ("state", "thinking", 45),
    "on_tool_start": ("expression", "curiosity", 55),
    "post_tool_call": ("expression", "relief", 40),
    "on_human_input_request": ("state", "listening", 50),
    "on_human_input_resolved": ("state", "thinking", 45),
    "pre_approval_request": ("expression", "confusion", 60),
    "post_approval_response": ("state", "thinking", 45),
    "post_llm_call": ("expression", "joy", 35),
    "api_request_error": ("expression", "sadness", 70),
    "on_session_end": ("state", "auto", 0),
}


def _event_name(payload: dict[str, Any]) -> str:
    return str(payload.get("hook_event_name") or payload.get("event") or "").strip()


def _commands(payload: dict[str, Any]) -> list[tuple[str, str]]:
    mapping = EVENTS.get(_event_name(payload))
    if mapping is None:
        return []
    kind, value, intensity = mapping
    commands = [(kind, value)]
    if kind == "expression":
        commands.insert(0, ("intensity", str(intensity)))
    return commands


def publish_commands(settings: Settings, commands: list[tuple[str, str]], dry_run: bool) -> None:
    if not commands:
        return
    if dry_run:
        for kind, value in commands:
            print(json.dumps({"topic": f"{settings.prefix}/set/{kind}", "payload": value}))
        return
    with MqttPublisher(settings) as mqtt:
        for kind, value in commands:
            mqtt.publish(f"{settings.prefix}/set/{kind}", value)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dry-run", action="store_true", help="print MQTT commands without connecting")
    parser.add_argument("--verbose", action="store_true", help="log ignored events")
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.INFO if args.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    try:
        raw = sys.stdin.read()
        payload = json.loads(raw) if raw.strip() else {}
        if not isinstance(payload, dict):
            raise ValueError("hook payload must be a JSON object")
        commands = _commands(payload)
        if not commands and args.verbose:
            LOG.info("ignored Hermes event: %s", _event_name(payload) or "<missing>")
        publish_commands(Settings.from_env(), commands, args.dry_run)
    except Exception as exc:  # Hooks are best effort and must not break Hermes.
        LOG.warning("display update skipped: %s", exc)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

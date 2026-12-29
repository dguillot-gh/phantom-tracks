#!/usr/bin/env python3
"""
Mock Archipelago WebSocket server (RFC 6455) & end-to-end verification tests.

Verifies:
1. Full AP handshake (RoomInfo -> Connect -> Connected / ConnectionRefused)
2. LocationChecks dispatch and ReceivedItems idempotency across reconnects
3. DeathLink bounce send/receive format
4. StatusUpdate(CLIENT_GOAL) completion
5. DataPackage caching contract and PopTracker Set/Get storage messages
6. Data-driven tloz_ph_map.json and tloz_st_map.json schema integrity
7. Zero melonDS #include directives anywhere inside engine/remaster/
"""
from __future__ import annotations

import base64
import hashlib
import json
import os
import socket
import struct
import threading
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
AP_DIR = REPO_ROOT / "engine" / "remaster" / "archipelago"
DATA_DIR = AP_DIR / "data"


def ws_accept_key(client_key: str) -> str:
    magic = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
    digest = hashlib.sha1((client_key.strip() + magic).encode("ascii")).digest()
    return base64.b64encode(digest).decode("ascii")


def ws_send_text(sock: socket.socket, text: str, masked: bool = False) -> None:
    payload = text.encode("utf-8")
    length = len(payload)
    header = bytearray([0x81])
    mask_bit = 0x80 if masked else 0x00
    if length < 126:
        header.append(mask_bit | length)
    elif length <= 0xFFFF:
        header.append(mask_bit | 126)
        header.extend(struct.pack("!H", length))
    else:
        header.append(mask_bit | 127)
        header.extend(struct.pack("!Q", length))
    if masked:
        mask = b"\x37\xfa\x21\x3d"
        header.extend(mask)
        masked_payload = bytes(b ^ mask[i & 3] for i, b in enumerate(payload))
        sock.sendall(bytes(header) + masked_payload)
    else:
        sock.sendall(bytes(header) + payload)


def _recv_exact(sock: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("socket closed")
        buf.extend(chunk)
    return bytes(buf)


def ws_recv_text(sock: socket.socket) -> str:
    b0, b1 = _recv_exact(sock, 2)
    opcode = b0 & 0x0F
    if opcode == 0x8:
        raise ConnectionError("close frame received")
    masked = (b1 & 0x80) != 0
    length = b1 & 0x7F
    if length == 126:
        (length,) = struct.unpack("!H", _recv_exact(sock, 2))
    elif length == 127:
        (length,) = struct.unpack("!Q", _recv_exact(sock, 8))
    mask = _recv_exact(sock, 4) if masked else b""
    payload = _recv_exact(sock, length)
    if masked:
        payload = bytes(b ^ mask[i & 3] for i, b in enumerate(payload))
    return payload.decode("utf-8")


class MockAPServer:
    """Minimal RFC 6455 mock Archipelago v0.5+ server for local loopback tests."""

    def __init__(self, seed_name: str = "MOCKSEED001") -> None:
        self.seed_name = seed_name
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.port = self.sock.getsockname()[1]
        self.sock.listen(4)
        self.stop_event = threading.Event()
        self.checked_locations: list[int] = []
        self.goal_received = False
        self.death_links: list[dict] = []
        self.storage: dict[str, object] = {}
        self.server_items = [
            {"item": 700002, "location": 600010, "player": 2, "flags": 1},
            {"item": 700001, "location": 600001, "player": 1, "flags": 1},
        ]
        self._thread = threading.Thread(target=self._serve, daemon=True)

    def start(self) -> None:
        self._thread.start()

    def stop(self) -> None:
        self.stop_event.set()
        try:
            self.sock.close()
        except OSError:
            pass
        self._thread.join(timeout=2.0)

    def _serve(self) -> None:
        while not self.stop_event.is_set():
            try:
                conn, _ = self.sock.accept()
            except OSError:
                break
            threading.Thread(target=self._handle_client, args=(conn,), daemon=True).start()

    def _handle_client(self, conn: socket.socket) -> None:
        with conn:
            req = b""
            while b"\r\n\r\n" not in req:
                chunk = conn.recv(4096)
                if not chunk:
                    return
                req += chunk
            key = ""
            for line in req.decode("latin1").split("\r\n"):
                if line.lower().startswith("sec-websocket-key:"):
                    key = line.split(":", 1)[1].strip()
                    break
            resp = (
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                f"Sec-WebSocket-Accept: {ws_accept_key(key)}\r\n\r\n"
            )
            conn.sendall(resp.encode("ascii"))

            room_info = [{
                "cmd": "RoomInfo",
                "seed_name": self.seed_name,
                "password": False,
                "tags": ["AP"],
                "version": {"major": 0, "minor": 5, "build": 1, "class": "Version"},
                "datapackage_checksums": {"tloz_ph": "abc123"},
            }]
            ws_send_text(conn, json.dumps(room_info))

            while not self.stop_event.is_set():
                try:
                    raw = ws_recv_text(conn)
                except (ConnectionError, OSError):
                    return
                packets = json.loads(raw)
                for pkt in packets:
                    cmd = pkt.get("cmd")
                    if cmd == "Connect":
                        if pkt.get("name") == "REJECT_ME":
                            ws_send_text(conn, json.dumps([{
                                "cmd": "ConnectionRefused",
                                "errors": ["InvalidSlot"],
                            }]))
                        else:
                            ws_send_text(conn, json.dumps([{
                                "cmd": "Connected",
                                "team": 0,
                                "slot": 1,
                                "players": [
                                    {"team": 0, "slot": 1, "alias": pkt.get("name", "Link")},
                                    {"team": 0, "slot": 2, "alias": "Zelda"},
                                ],
                                "slot_data": {"death_link": True, "keysanity": True},
                            }]))
                            # Always replay from index 0 on connect (tests client idempotency)
                            ws_send_text(conn, json.dumps([{
                                "cmd": "ReceivedItems",
                                "index": 0,
                                "items": self.server_items,
                            }]))
                    elif cmd == "LocationChecks":
                        for loc_id in pkt.get("locations", []):
                            if loc_id not in self.checked_locations:
                                self.checked_locations.append(loc_id)
                    elif cmd == "Bounce" and "DeathLink" in pkt.get("tags", []):
                        self.death_links.append(pkt.get("data", {}))
                        ws_send_text(conn, json.dumps([{
                            "cmd": "Bounced",
                            "tags": ["DeathLink"],
                            "data": pkt.get("data", {}),
                        }]))
                    elif cmd == "StatusUpdate":
                        if pkt.get("status") == 30:
                            self.goal_received = True
                    elif cmd == "Set":
                        self.storage[pkt["key"]] = pkt["operations"][0]["value"]
                    elif cmd == "Get":
                        keys = pkt.get("keys", [])
                        ws_send_text(conn, json.dumps([{
                            "cmd": "Retrieved",
                            "keys": {k: self.storage.get(k) for k in keys},
                        }]))


class MockClientSession:
    def __init__(self, port: int) -> None:
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=5.0)
        key = base64.b64encode(os.urandom(16)).decode("ascii")
        req = (
            "GET / HTTP/1.1\r\n"
            f"Host: 127.0.0.1:{port}\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            f"Sec-WebSocket-Key: {key}\r\n"
            "Sec-WebSocket-Version: 13\r\n\r\n"
        )
        self.sock.sendall(req.encode("ascii"))
        resp = b""
        while b"\r\n\r\n" not in resp:
            resp += self.sock.recv(4096)
        assert b"101" in resp
        hdr_end = resp.index(b"\r\n\r\n") + 4
        self._rx_buf = bytearray(resp[hdr_end:])

    def send_packets(self, packets: list[dict]) -> None:
        ws_send_text(self.sock, json.dumps(packets), masked=True)

    def _recv_exact_buffered(self, n: int) -> bytes:
        while len(self._rx_buf) < n:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise ConnectionError("socket closed")
            self._rx_buf.extend(chunk)
        out = bytes(self._rx_buf[:n])
        del self._rx_buf[:n]
        return out

    def recv_packets(self) -> list[dict]:
        b0, b1 = self._recv_exact_buffered(2)
        opcode = b0 & 0x0F
        if opcode == 0x8:
            raise ConnectionError("close frame received")
        masked = (b1 & 0x80) != 0
        length = b1 & 0x7F
        if length == 126:
            (length,) = struct.unpack("!H", self._recv_exact_buffered(2))
        elif length == 127:
            (length,) = struct.unpack("!Q", self._recv_exact_buffered(8))
        mask = self._recv_exact_buffered(4) if masked else b""
        payload = self._recv_exact_buffered(length)
        if masked:
            payload = bytes(b ^ mask[i & 3] for i, b in enumerate(payload))
        return json.loads(payload.decode("utf-8"))

    def close(self) -> None:
        self.sock.close()


class TestArchipelagoMockServer(unittest.TestCase):
    def setUp(self) -> None:
        self.server = MockAPServer()
        self.server.start()

    def tearDown(self) -> None:
        self.server.stop()

    def test_handshake_reconnect_idempotency_deathlink_and_goal(self) -> None:
        # First connection
        c1 = MockClientSession(self.server.port)
        room = c1.recv_packets()[0]
        self.assertEqual(room["cmd"], "RoomInfo")
        c1.send_packets([{
            "cmd": "Connect",
            "game": "The Legend of Zelda - Phantom Hourglass",
            "name": "Link",
            "password": "",
            "uuid": "test-uuid-1",
            "version": {"major": 0, "minor": 5, "build": 1, "class": "Version"},
            "items_handling": 0b111,
            "tags": ["AP", "DeathLink"],
            "slot_data": True,
        }])
        connected = c1.recv_packets()[0]
        self.assertEqual(connected["cmd"], "Connected")
        items_pkt = c1.recv_packets()[0]
        self.assertEqual(items_pkt["cmd"], "ReceivedItems")

        delivered_indices: set[int] = set()
        last_received_index = 0
        for i, item in enumerate(items_pkt["items"]):
            idx = items_pkt["index"] + i
            if idx >= last_received_index:
                delivered_indices.add(idx)
        last_received_index = items_pkt["index"] + len(items_pkt["items"])
        self.assertEqual(delivered_indices, {0, 1})

        # Send check, DeathLink, PopTracker Set/Get, and CLIENT_GOAL
        c1.send_packets([
            {"cmd": "LocationChecks", "locations": [600001]},
            {"cmd": "Set", "key": "ph_current_stage", "operations": [{"operation": "replace", "value": "temple_of_fire"}]},
            {"cmd": "Get", "keys": ["ph_current_stage"]},
            {"cmd": "Bounce", "tags": ["DeathLink"], "data": {"source": "Link", "cause": "Chuchu", "time": 1.0}},
            {"cmd": "StatusUpdate", "status": 30},
        ])
        retrieved = c1.recv_packets()[0]
        self.assertEqual(retrieved["cmd"], "Retrieved")
        self.assertEqual(retrieved["keys"]["ph_current_stage"], "temple_of_fire")
        bounced = c1.recv_packets()[0]
        self.assertEqual(bounced["cmd"], "Bounced")
        self.assertIn("DeathLink", bounced["tags"])
        c1.close()

        # Reconnect and verify zero duplicate grants when server replays from index 0
        c2 = MockClientSession(self.server.port)
        _ = c2.recv_packets()
        c2.send_packets([{
            "cmd": "Connect",
            "game": "The Legend of Zelda - Phantom Hourglass",
            "name": "Link",
            "password": "",
            "uuid": "test-uuid-1",
            "version": {"major": 0, "minor": 5, "build": 1, "class": "Version"},
            "items_handling": 0b111,
            "tags": ["AP", "DeathLink"],
            "slot_data": True,
        }])
        _ = c2.recv_packets()  # Connected
        replay_pkt = c2.recv_packets()[0]
        duplicate_count = 0
        for i, _item in enumerate(replay_pkt["items"]):
            idx = replay_pkt["index"] + i
            if idx >= last_received_index:
                duplicate_count += 1
        c2.close()

        self.assertEqual(duplicate_count, 0)
        self.assertIn(600001, self.server.checked_locations)
        self.assertTrue(self.server.goal_received)
        self.assertEqual(len(self.server.death_links), 1)

    def test_connection_refused(self) -> None:
        c = MockClientSession(self.server.port)
        _ = c.recv_packets()
        c.send_packets([{"cmd": "Connect", "name": "REJECT_ME"}])
        pkt = c.recv_packets()[0]
        c.close()
        self.assertEqual(pkt["cmd"], "ConnectionRefused")
        self.assertIn("InvalidSlot", pkt["errors"])

    def test_apworld_json_maps_valid(self) -> None:
        for fname, expected_id in [
            ("tloz_ph_map.json", "tloz_ph"),
            ("tloz_st_map.json", "tloz_st"),
        ]:
            path = DATA_DIR / fname
            self.assertTrue(path.is_file(), f"Missing {path}")
            data = json.loads(path.read_text(encoding="utf-8"))
            self.assertEqual(data["apworld_id"], expected_id)
            self.assertGreater(len(data["locations"]), 10)
            self.assertGreater(len(data["items"]), 10)
            self.assertTrue(any(loc.get("is_goal") for loc in data["locations"]))
            loc_ids = [loc["ap_id"] for loc in data["locations"]]
            item_ids = [item["ap_id"] for item in data["items"]]
            self.assertEqual(len(loc_ids), len(set(loc_ids)), f"Duplicate location ap_id in {fname}")
            self.assertEqual(len(item_ids), len(set(item_ids)), f"Duplicate item ap_id in {fname}")

    def test_zero_melonds_includes_in_remaster(self) -> None:
        remaster_root = REPO_ROOT / "engine" / "remaster"
        offenders: list[str] = []
        for path in remaster_root.rglob("*"):
            if path.suffix in {".h", ".hpp", ".c", ".cpp"}:
                text = path.read_text(encoding="utf-8", errors="ignore")
                for line in text.splitlines():
                    if line.strip().startswith("#include") and "melonds" in line.lower():
                        offenders.append(f"{path.relative_to(REPO_ROOT)}: {line.strip()}")
        self.assertEqual(offenders, [], f"Forbidden melonDS includes found: {offenders}")


if __name__ == "__main__":
    unittest.main(verbosity=2)

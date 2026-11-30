#!/usr/bin/env python3
"""Minimal reference lobby / matchmaking / relay server for the NativeFps client.

Usage:  python3 server/matchmaker.py --port 7777 --players 2

Wire format (little-endian): u16 length | u8 type | payload, see NetProtocol.h.
The server is intentionally simple: it matches players first-come first-served
and relays state and fire packets between members of the same match. It does
not validate gameplay, so it is meant for development and testing only.
"""
import argparse
import asyncio
import itertools
import logging
import struct

C_HELLO, C_QUEUE, C_CANCEL, C_STATE, C_FIRE = 1, 2, 3, 4, 5
S_WELCOME, S_QUEUE, S_MATCH, S_STATE, S_FIRE, S_LEFT, S_ERROR = 101, 102, 103, 104, 105, 106, 107

PROTOCOL_VERSION = 1
MAX_PACKET = 2048
STATE_SIZE = struct.calcsize("<5fBBB")
FIRE_SIZE = struct.calcsize("<6fBIH")

log = logging.getLogger("matchmaker")


def pack_str(text: str) -> bytes:
    raw = text.encode("utf-8")[:255]
    return bytes([len(raw)]) + raw


def read_str(data: bytes, offset: int):
    if offset >= len(data):
        return "", offset
    length = data[offset]
    raw = data[offset + 1: offset + 1 + length]
    return raw.decode("utf-8", errors="replace"), offset + 1 + length


class Client:
    def __init__(self, writer: asyncio.StreamWriter, player_id: int):
        self.writer = writer
        self.id = player_id
        self.nickname = ""
        self.identified = False
        self.match = None

    def send(self, packet_type: int, payload: bytes = b"") -> None:
        body = bytes([packet_type]) + payload
        try:
            self.writer.write(struct.pack("<H", len(body)) + body)
        except (ConnectionError, RuntimeError):
            pass


class Server:
    def __init__(self, players_per_match: int):
        self.players_per_match = players_per_match
        self.queue = []
        self.next_player_id = itertools.count(100)
        self.next_match_id = itertools.count(1)

    def broadcast_queue_status(self) -> None:
        payload = bytes([len(self.queue), self.players_per_match])
        for client in self.queue:
            client.send(S_QUEUE, payload)

    def try_start_match(self) -> None:
        while len(self.queue) >= self.players_per_match:
            members = self.queue[: self.players_per_match]
            del self.queue[: self.players_per_match]
            match_id = next(self.next_match_id)
            payload = struct.pack("<IB", match_id, len(members))
            for spawn_index, member in enumerate(members):
                member.match = members
                payload += struct.pack("<I", member.id) + pack_str(member.nickname)
                payload += bytes([spawn_index])
            for member in members:
                member.send(S_MATCH, payload)
            log.info("Match %d started with %s", match_id, [m.nickname for m in members])
        self.broadcast_queue_status()

    def remove(self, client: Client) -> None:
        if client in self.queue:
            self.queue.remove(client)
            self.broadcast_queue_status()
        if client.match is not None:
            members = client.match
            if client in members:
                members.remove(client)
            for other in members:
                other.send(S_LEFT, struct.pack("<I", client.id))
            client.match = None

    def dispatch(self, client: Client, packet_type: int, payload: bytes) -> None:
        if packet_type == C_HELLO:
            if len(payload) < 1 or payload[0] != PROTOCOL_VERSION:
                client.send(S_ERROR, pack_str("Unsupported protocol version"))
                return
            nickname, _ = read_str(payload, 1)
            client.nickname = nickname.strip()[:16] or f"Player{client.id}"
            client.identified = True
            client.send(S_WELCOME, struct.pack("<I", client.id))
            log.info("Player %d identified as %s", client.id, client.nickname)
        elif not client.identified:
            client.send(S_ERROR, pack_str("Send HELLO first"))
        elif packet_type == C_QUEUE:
            if client.match is None and client not in self.queue:
                self.queue.append(client)
                self.try_start_match()
        elif packet_type == C_CANCEL:
            if client in self.queue:
                self.queue.remove(client)
                self.broadcast_queue_status()
        elif packet_type in (C_STATE, C_FIRE) and client.match is not None:
            expected = STATE_SIZE if packet_type == C_STATE else FIRE_SIZE
            if len(payload) != expected:
                return
            out_type = S_STATE if packet_type == C_STATE else S_FIRE
            relayed = struct.pack("<I", client.id) + payload
            for other in client.match:
                if other is not client:
                    other.send(out_type, relayed)


async def handle_connection(server: Server, reader: asyncio.StreamReader,
                            writer: asyncio.StreamWriter) -> None:
    client = Client(writer, next(server.next_player_id))
    peer = writer.get_extra_info("peername")
    log.info("Connection from %s as player %d", peer, client.id)
    try:
        while True:
            (length,) = struct.unpack("<H", await reader.readexactly(2))
            if length == 0 or length > MAX_PACKET:
                break
            body = await reader.readexactly(length)
            server.dispatch(client, body[0], body[1:])
    except (asyncio.IncompleteReadError, ConnectionError):
        pass
    finally:
        server.remove(client)
        writer.close()
        log.info("Player %d disconnected", client.id)


async def main() -> None:
    parser = argparse.ArgumentParser(description="NativeFps reference matchmaking server")
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=7777)
    parser.add_argument("--players", type=int, default=2, help="players needed to start a match")
    args = parser.parse_args()

    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    server = Server(max(1, args.players))
    tcp = await asyncio.start_server(
        lambda r, w: handle_connection(server, r, w), args.host, args.port)
    log.info("Listening on %s:%d, %d players per match", args.host, args.port, args.players)
    async with tcp:
        await tcp.serve_forever()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass

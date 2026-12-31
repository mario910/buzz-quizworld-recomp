"""Opt-in RPCN Matching2 rendezvous for two Quiz World clients.

RPCN v34 np2_structs.proto. Only the two participants in the temporary
room can receive room traffic. Never issue SendMessage to an account.
"""

import hashlib
import select
import struct
import time
from collections import deque
from contextlib import contextmanager

COM = b"BCES00647_00"
SERVERS, WORLDS, CREATE, JOIN, LEAVE, SEARCH, SEND_ROOM = 12, 13, 14, 15, 16, 17, 26
JOINED, ROOM_MESSAGE = 0, 9
MARKER = b"BQWP\x03"


class RoomError(ValueError):
    pass


def varint(n):
    if not 0 <= n < 1 << 64:
        raise RoomError("Invalid integer")
    result = bytearray()
    while n >= 128:
        result.append((n & 127) | 128)
        n >>= 7
    return bytes(result) + bytes([n])


def pb(tag, value):
    if isinstance(value, bytes):
        return varint(tag * 8 + 2) + varint(len(value)) + value
    return varint(tag * 8) + varint(value)


def wrapped(tag, n):
    return pb(tag, pb(1, n))


def fields(data):
    pos = 0

    def read():
        nonlocal pos
        value = 0
        for shift in range(0, 70, 7):
            if pos >= len(data):
                break
            v = data[pos]
            pos += 1
            value |= (v & 127) << shift
            if v < 128 and value < 1 << 64:
                return value
        raise RoomError("Malformed RPCN integer")

    result = {}
    while pos < len(data):
        tag, wire = divmod(read(), 8)
        if not tag or wire not in (0, 2):
            raise RoomError("Invalid RPCN field")
        if wire == 0:
            value = read()
        else:
            size = read()
            if size > len(data) - pos:
                raise RoomError("Truncated RPCN field")
            value = data[pos : pos + size]
            pos += size
        result.setdefault(tag, []).append(value)
    return result


def one(data, tag, kind=bytes):
    values = fields(data).get(tag, [])
    if len(values) != 1 or not isinstance(values[0], kind):
        raise RoomError("Missing or repeated RPCN field")
    return values[0]


def unpack(data):
    if len(data) < 4 or int.from_bytes(data[:4], "little") != len(data) - 4:
        raise RoomError("Invalid room reply")
    return data[4:]


class Room:
    def __init__(self, api, tls, name, peer, timeout):
        api.validate_name(peer)
        self.api, self.tls = api, tls
        self.me, self.peer = name.lower().encode("ascii"), peer.lower().encode("ascii")
        if self.me == self.peer:
            raise RoomError("Expected two players")
        self.deadline = time.monotonic() + timeout
        self.check_cancel = None
        self.on_message = None
        self.purpose = b''
        self.id = None
        self.seq = 200
        self.events = deque(maxlen=32)

    def read(self, deadline):
        left = deadline - time.monotonic()
        if left <= 0 or (
            not self.tls.pending() and not select.select([self.tls], [], [], left)[0]
        ):
            raise RoomError("No compatible client confirmed in time.")
        frame = self.api.receive(self.tls)
        # Deliver interleaved NP Basic notifications without abandoning a
        # pending command. The reply must be drained before leaving a room.
        if self.on_message and frame[:2] == (2, 10):
            self.on_message(frame[3])
        return frame

    def request(self, op, body=b""):
        self.seq += 1
        data = COM + (
            body if op in (SERVERS, WORLDS) else self.api.LENGTH.pack(len(body)) + body
        )
        if op != LEAVE and time.monotonic() >= self.deadline:
            raise RoomError("Room check timed out")
        # Drain the response to each request already sent, even at the
        # discovery deadline. Tickets share this ordered TLS stream.
        end = time.monotonic() + 3
        header = self.api.HEADER
        self.tls.sendall(header.pack(0, op, header.size + len(data), self.seq) + data)
        while True:
            kind, cmd, seq, reply = self.read(end)
            if kind == 2:
                if cmd in (JOINED, ROOM_MESSAGE):
                    self.events.append((cmd, reply))
                continue
            if (kind, cmd, seq) != (1, op, self.seq) or not reply:
                raise RoomError("Unexpected RPCN room reply")
            if reply[0]:
                raise RoomError(f"RPCN room command {op} failed ({reply[0]})")
            return reply[1:]

    def event(self, op):
        while True:
            if self.events:
                cmd, data = self.events.popleft()
            else:
                if self.check_cancel:
                    self.check_cancel()
                    remaining = self.deadline - time.monotonic()
                    if (
                        remaining > 0
                        and not self.tls.pending()
                        and not select.select([self.tls], [], [], min(0.15, remaining))[
                            0
                        ]
                    ):
                        continue
                kind, cmd, _, data = self.read(self.deadline)
                if kind != 2:
                    raise RoomError("Unexpected reply during discovery")
            if cmd in (1, 2):
                raise RoomError("Peer left")
            if cmd == op:
                return data

    def open(self):
        servers = self.request(SERVERS)
        if len(servers) < 4:
            raise RoomError("No matching server")
        worlds = self.request(WORLDS, servers[2:4])
        if len(worlds) < 8:
            raise RoomError("No matching world")
        world = int.from_bytes(worlds[4:8], "little")
        # No pack data or user-supplied strings in the searchable attribute.
        pair = b"\0".join(sorted([self.me, self.peer]))
        if self.purpose:
            pair = self.purpose + b"\0" + pair
        attr = wrapped(1, 0x54) + pb(2, MARKER + hashlib.sha256(pair).digest())
        if self.me < self.peer:
            create = pb(1, world) + pb(3, 2) + pb(7, attr) + wrapped(16, 0)
            internal = one(unpack(self.request(CREATE, create)), 1)
            self.id = one(internal, 4, int)
            while True:
                notice = unpack(self.event(JOINED))
                if one(notice, 1, int) == self.id:
                    self.remote = self.member(one(one(notice, 2), 1))
                    return
        search = (
            pb(1, 1)
            + pb(2, world)
            + pb(4, 1)
            + pb(5, 20)
            + pb(9, wrapped(1, 1) + pb(2, attr))
        )
        while True:
            if self.check_cancel:
                self.check_cancel()
            rooms = fields(unpack(self.request(SEARCH, search))).get(3, [])
            for room in rooms:
                if one(one(room, 12), 1).lower() != self.peer:
                    continue
                target = one(room, 6, int)
                reply = self.request(JOIN, pb(1, target) + wrapped(6, 0))
                self.id = target
                internal = one(unpack(reply), 1)
                members = fields(internal).get(7, [])
                if one(internal, 4, int) != target or len(members) != 2:
                    raise RoomError("Roster changed")
                for member in members:
                    if one(one(member, 1), 1).lower() == self.peer:
                        self.remote = self.member(member)
                        return
                raise RoomError("Unexpected room owner")
            time.sleep(min(0.65, max(0, self.deadline - time.monotonic())))

    def member(self, data):
        if one(one(data, 1), 1).lower() != self.peer:
            raise RoomError("Unexpected player")
        return one(data, 3, int)

    def send(self, data):
        self.request(
            SEND_ROOM,
            pb(1, self.id)
            + wrapped(2, 2)
            + wrapped(3, self.remote)
            + pb(4, MARKER + data)
            + wrapped(5, 1),
        )

    def receive(self):
        while True:
            data = self.event(ROOM_MESSAGE)
            if len(data) < 14 or struct.unpack_from("<QH", data) != (
                self.id,
                self.remote,
            ):
                continue
            info = unpack(data[10:])
            if one(one(info, 4), 1).lower() != self.peer:
                continue
            payload = one(info, 5)
            if payload.startswith(MARKER):
                return payload[len(MARKER) :]


def rematch(api, tls, name, peer, world):
    """Only the agreed owner may supply the Revival world to this pair."""
    with rendezvous(api, tls, name, peer, 25) as room:
        if room.me < room.peer:
            if not 0 < world < 1 << 24:
                raise RoomError("Invalid rematch world")
            room.send(b"world/" + struct.pack("<I", world))
            if room.receive() != b"joined":
                raise RoomError("Missing world acknowledgement")
        else:
            data = room.receive()
            if world or len(data) != 10 or not data.startswith(b"world/"):
                raise RoomError("Invalid rematch response")
            world = struct.unpack_from("<I", data, 6)[0]
            if not 0 < world < 1 << 24:
                raise RoomError("Invalid rematch world")
            room.send(b"joined")
    return world


@contextmanager
def rendezvous(api, tls, name, peer, timeout, *, on_message=None, cancel=None, purpose=b''):
    room = Room(api, tls, name, peer, timeout)
    room.purpose = b'rematch' if on_message else purpose
    room.on_message = on_message
    room.check_cancel = cancel
    try:
        room.open()
        yield room
    finally:
        if room.id is not None:
            room.request(LEAVE, pb(1, room.id))

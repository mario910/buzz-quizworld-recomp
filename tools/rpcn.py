"""Opt-in RPCN v34 login and ticket transport for Quiz World. See docs/rpcn.md."""

import argparse
import getpass
import hashlib
import os
import queue
import re
import select
import socket
import ssl
import struct
import subprocess
import sys
import threading
import ipaddress
import time
from pathlib import Path

import rpcn_packs
from rpcn_rooms import RoomError, fields, pb, wrapped, rematch, rendezvous, unpack

HOST = "np.rpcs3.net"
PORT = 31313
VERSION = 34
HEADER = struct.Struct("<BHIQ")
PIN = "7028ad2117139eea9e1fe14713d0cb4fcd8815b2f39ab4e10ff6725a38afd155"
LOGIN, CREATE, SEND_TOKEN, TICKET, TIME = 0, 2, 4, 28, 37
AVATAR = b"https://rpcs3.net/cdn/netplay/DefaultAvatar.png"
LENGTH = struct.Struct("<I")


class ProtocolError(Exception):
    pass


class RequestDenied(ProtocolError):
    """Server returned a complete error response, so the stream is still usable."""


CONTEXT = b"NPWR00540_00"
SEND_MESSAGE, SET_PRESENCE = 29, 51


def presence(data):
    context = data[:12]
    tail = data[12:].split(b"\0", 3)
    if len(tail) != 4 or len(tail[3]) < 4:
        raise ProtocolError("Invalid friend presence")
    size = LENGTH.unpack_from(tail[3])[0]
    if size > 128 or len(tail[3]) < 4 + size:
        raise ProtocolError("Invalid friend presence size")
    return (1, tail[3][4:4+size]) if context == CONTEXT else (9, b""), tail[3][4+size:]


def friend_id(raw):
    return bool(re.fullmatch(rb"[A-Za-z][A-Za-z0-9_-]{2,15}", raw))


class FriendInputError(ProtocolError):
    pass


class Friends:
    def __init__(self, data):
        self.roster = {}
        self.activities = {}
        self.activity = b""
        self.output = None
        self.last = None
        self.sent, self.received, self.blocked = set(), set(), set()
        if len(data) < 4:
            raise ProtocolError("Missing RPCN friends")
        count = LENGTH.unpack_from(data)[0]
        data = data[4:]
        for _ in range(count):
            peer, _, rest = data.partition(b"\0")
            if not friend_id(peer) or not rest:
                raise ProtocolError("Invalid friend entry")
            state, data = presence(rest[1:])
            self.roster[peer] = state if rest[0] else (0, b"")
            if rest[0] and state[0] == 1:
                self.activities[peer] = rest[13:].split(b"\0", 3)[2]

        for group in (self.sent, self.received, self.blocked):
            if len(data) < 4:
                raise ProtocolError("Incomplete RPCN friend lists")
            count = LENGTH.unpack_from(data)[0]
            data = data[4:]
            for _ in range(count):
                peer, sep, data = data.partition(b"\0")
                if not sep or not friend_id(peer):
                    raise ProtocolError("Invalid RPCN friend list")
                group.add(peer)

    def snapshot(self):
        rows = [(peer.decode(), "friend", state[0]) for peer, state in self.roster.items()]
        rows.extend((peer.decode(), "incoming", 0) for peer in self.received)
        rows.extend((peer.decode(), "sent", 0) for peer in self.sent)
        return sorted(rows, key=lambda row: (row[1] != "incoming", row[1], not row[2], row[0].lower()))

    def change(self, tls, sequence, name, action, target):
        if not friend_id(target.encode()):
            raise FriendInputError("Enter a valid RPCN ID.")
        key = target.lower().encode()
        if name.lower() == target.lower():
            raise FriendInputError("Enter another player's RPCN ID.")
        groups = {"remove": self.roster, "accept": self.received,
                  "decline": self.received, "cancel": self.sent}
        if action == "add":
            if any(peer.lower() == key for group in (self.blocked, self.sent, self.received, self.roster)
                   for peer in group):
                raise FriendInputError("Check existing friends, requests and blocked players first.")
        elif action not in groups or target.encode() not in groups[action]:
            raise FriendInputError("This entry has changed. Check the list again.")
        peer = target.encode()
        # The server may deliver FriendNew / FriendLost before the command reply.
        call(tls, 8 if action in ("add", "accept") else 9, sequence, peer + b"\0")
        if action == "add":
            if not any(p.lower() == key for p in self.roster):
                self.sent.add(peer)
        elif action == "accept":
            self.received.discard(peer)
            self.roster.setdefault(peer, (0, b""))
        else:
            self.update(7, peer + b"\0")

    def emit(self, peer, state):
        if self.output is not None:
            event, body = state
            frame = b"BQI/" + bytes([event]) + peer + b"\0" + body
            self.output.write(LENGTH.pack(len(frame)) + frame)

    def update(self, op, data):
        if op == 10:
            msg = basic_message(data)
            if msg and msg[0] in self.roster and invitation(msg[0], msg[1]):
                self.emit(msg[0], (2, msg[1]))
            return
        if op not in (5, 6, 7, 8, 11):
            return
        peer, _, rest = data[{6:1, 8:9}.get(op, 0):].partition(b"\0")
        if not friend_id(peer) or (op in (8, 11) and peer not in self.roster):
            return
        if op == 5:
            if peer not in self.roster:
                self.received.add(peer)
            return
        if op in (6, 7):
            for group in (self.sent, self.received):
                group.difference_update([p for p in group if p.lower() == peer.lower()])
        self.activities.pop(peer, None)
        if op == 7:
            if self.roster.pop(peer, None) is None:
                return
            self.emit(peer, (10, b""))
            return
        if op == 11:
            state, _ = presence(rest)
            if state[0] == 1:
                self.activities[peer] = rest[12:].split(b"\0", 3)[2]
        else:
            state = (9 if data[0] else 0, b"")
        if self.roster.get(peer) != state:
            self.roster[peer] = state
            self.emit(peer, state)

    def request(self, name, request):
        if request.startswith(b"P") and len(request) <= 129:
            if request == self.last:
                return
            self.last = request
            body = pb(1, b"Buzz! Quiz World") + pb(4, request[1:])
            if self.activity:
                body += pb(3, self.activity)
            return SET_PRESENCE, CONTEXT + LENGTH.pack(len(body)) + body
        if request.startswith(b"M"):
            peer, _, data = request[1:].partition(b"\0")
            if peer in self.roster and invitation(name.encode(), data):
                msg = pb(1, CONTEXT) + wrapped(3, 1) + pb(4, b"") + pb(8, data)
                body = pb(1, msg) + pb(2, peer)
                return SEND_MESSAGE, LENGTH.pack(len(body)) + body


def friend_session(tls, name, commands, events, *, structured=False):
    """Keep the socket on one worker, including when switching to play."""
    sequence = 100
    last = None
    while True:
        rows = tls.friends.snapshot()
        if rows != last:
            events.put(("friends", rows))
            last = rows
        if tls.pending() or select.select([tls], [], [], 0)[0]:
            if receive(tls)[0] != 2:
                raise ProtocolError("Unexpected RPCN friend response")
            continue
        try:
            action, target = commands.get(timeout=0.15)
        except queue.Empty:
            continue
        if action in ("play", "logout"):
            return action
        sequence += 1
        try:
            tls.friends.change(tls, sequence, name, action, target)
        except (RequestDenied, FriendInputError) as error:
            events.put(("denied", getattr(error, "code", 0)) if structured else ("changed", str(error)))
        else:
            if structured:
                events.put(("done", action))
                continue
            events.put(("sent" if action == "add" else "changed", {
                "add": "Friend request sent.", "remove": "Friend removed.",
                "accept": "Friend request accepted.", "cancel": "Request cancelled.",
                "decline": "Friend request declined.",
            }[action]))


def invitation(sender, data):
    lines = data.removesuffix(b"\0").removesuffix(b"\n").split(b"\n")
    # Quiz World uses seven newline-delimited fields for friend games.
    # Rematch announcements (12/14) stay on their separate, opt-in path.
    return (
        len(lines) == 7 and lines[0] in (b"0", b"1", b"2", b"3", b"4", b"5")
        and lines[1].lower() == sender.lower()
        and 0 < len(lines[2]) <= 63
        and re.fullmatch(rb"-1|[0-9]{1,8}", lines[3]) is not None
        and len(lines[4]) <= 8 and len(lines[5]) <= 16
        and re.fullmatch(rb"[0-9]", lines[6]) is not None
        and not re.search(rb"[\x00-\x1f]", b"".join(lines))
    )


def basic_message(payload):
    if len(payload) > 1024:
        return None
    sender, sep, body = payload.partition(b"\0")
    if not sep or not re.fullmatch(rb"[A-Za-z][A-Za-z0-9_-]{2,15}", sender):
        return None
    try:
        msg = fields(unpack(body))
    except RoomError:
        return None
    if (
        msg.get(1) != [b"NPWR00540_00"]
        or msg.get(3) != [b"\x08\x01"]
        or msg.get(4, [b""]) not in ([b""], [b"\x08\x00"])
        or msg.get(5, [0]) != [0]
        or 6 in msg or 7 in msg
        or len(msg.get(8, [])) != 1
    ):
        return None
    data = msg[8][0]
    if not isinstance(data, bytes) or len(data) > 512:
        return None
    return sender, data


def retail_world(payload):
    msg = basic_message(payload)
    if not msg:
        return None
    sender, data = msg
    lines = data.removesuffix(b"\0").removesuffix(b"\n").split(b"\n")
    if (
        len(lines) != 7 or lines[0] != b"12" or lines[1].lower() != sender.lower()
        or lines[6] != b"0" or not re.fullmatch(rb"[1-9]\d{0,7}", lines[3])
    ):
        return None
    world = int(lines[3])
    if world < 1 << 24:
        return sender.decode("ascii").lower(), world
    return None


def standard_rematch(tls, name, peer, recent):
    """Wait for the stock world or mutual confirmation from another port."""
    validate_name(peer)
    peer = peer.lower()
    if name.lower() == peer:
        raise RoomError("Expected a different opponent")
    if recent and recent[0] == peer and time.monotonic() - recent[2] < 15:
        return f"world/{recent[1]}"

    world = None

    def observe(data):
        nonlocal world
        event = retail_world(data)
        if event and event[0] == peer:
            world = event[1]

    def cancel():
        if world:
            raise RoomError("Received native world")

    # Two standard recomp clients would both wait for a native notification.
    # Only peers opting into Rematch join this temporary Matching2 room.
    end = time.monotonic() + 26
    try:
        with rendezvous(sys.modules[__name__], tls, name, peer, 23,
                        on_message=observe, cancel=cancel) as room:
            room.send(b"standard")
            if room.receive() != b"standard":
                raise RoomError("Unexpected rematch response")
    except RoomError:
        # Keep receiving native announcements even if Matching2 is down.
        while not world and (left := end - time.monotonic()) > 0:
            if not tls.pending() and not select.select([tls], [], [], left)[0]:
                break
            kind, op, _, data = receive(tls)
            if kind != 2:
                raise ProtocolError("Unexpected rematch frame")
            if op == 10:
                observe(data)
        if not world:
            raise RoomError("Rematch timed out") from None
    return f"world/{world}" if world else "paired"


# No background retries. Bound manual reconnect attempts in a running worker.
_connect_lock = threading.Lock()
_next_connection = 0.0


def require_provider():
    if "BUZZ_ONLINE_DISABLED" in os.environ:
        raise ProtocolError("Online disabled")
    try:
        address = ipaddress.IPv4Address(os.environ.get("BUZZ_REVIVAL_IPV4", ""))
        if not 0 < address.packed[0] < 224:
            raise ValueError
    except ValueError:
        raise ProtocolError("Configure BUZZ_REVIVAL_IPV4 before online play") from None


def connect():
    global _next_connection
    if "BUZZ_ONLINE_DISABLED" in os.environ:
        raise ProtocolError("Online disabled")
    with _connect_lock:
        now = time.monotonic()
        if now < _next_connection:
            raise ProtocolError("Wait a moment before reconnecting")
        _next_connection = now + 3
    # RPCN uses a self-signed certificate with subject CN=RPCN.
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.load_verify_locations(str(Path(__file__).with_name("rpcn-server.crt")))
    with socket.create_connection((HOST, PORT), timeout=10) as tcp:
        tls = context.wrap_socket(tcp, server_hostname="RPCN")
    if hashlib.sha256(tls.getpeercert(binary_form=True)).hexdigest() != PIN:
        tls.close()
        raise ProtocolError("RPCN certificate changed")
    return tls


def exact(read, count):
    data = bytearray()
    while len(data) < count:
        part = read(count - len(data))
        if not part:
            raise EOFError("Connection closed")
        data.extend(part)
    return bytes(data)


def receive(tls):
    kind, command, size, number = HEADER.unpack(exact(tls.recv, HEADER.size))
    if not HEADER.size <= size <= 1024 * 1024:
        raise ProtocolError("Invalid RPCN frame length")
    data = exact(tls.recv, size - HEADER.size)
    if kind == 2 and hasattr(tls, "friends"):
        tls.friends.update(command, data)
    return kind, command, number, data


def hello(tls):
    kind, _, _, payload = receive(tls)
    if kind != 3 or payload != LENGTH.pack(VERSION):
        raise ProtocolError("Unsupported RPCN server greeting")


def call(tls, command, number, payload):
    tls.sendall(HEADER.pack(0, command, HEADER.size + len(payload), number) + payload)
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        kind, op, sequence, data = receive(tls)
        if kind == 2:
            continue
        if (kind, op, sequence) != (1, command, number) or not data:
            raise ProtocolError("Unexpected RPCN response")
        if data[0]:
            errors = {
                3: "Invalid account details.",
                4: "RPCN rate limit. Wait before trying again.",
                6: "Already signed in. Close RPCS3 first.",
                7: "Invalid RPCN name",
                8: "Invalid RPCN password",
                9: "Invalid RPCN token",
                10: "RPCN could not create the account.",
                11: "That RPCN ID is taken. Choose another name.",
                12: "RPCN does not accept this email provider.",
                13: "Email already registered. Sign in or request the token again.",
                25: "RPCN could not deliver the email.",
                26: "RPCN ID or request not found.",
                27: "RPCN denied this friend request.",
                28: "This player is already a friend.",
            }
            error = RequestDenied(errors.get(data[0], f"RPCN returned error {data[0]}"))
            error.code = data[0]
            raise error
        return data[1:]
    raise ProtocolError("RPCN reply timed out")


def validate_name(name):
    if not re.fullmatch(r"[a-zA-Z][a-zA-Z0-9_-]{2,15}", name):
        raise ProtocolError(
            "Use 3-16 characters, starting with a letter. Letters, digits, - and _ only."
        )


def validate_account(name, password):
    validate_name(name)
    if not password or "\0" in password:
        raise ProtocolError("Enter your RPCN password.")


def credentials(name, password):
    validate_account(name, password)
    digest = hashlib.pbkdf2_hmac(
        "sha3_256",
        password.encode(),
        b"No matter where you go, everybody's connected.",
        200000,
        32,
    )
    return name.encode() + b"\0" + digest.hex().upper().encode() + b"\0"


def validate_email(email):
    local, _, domain = email.partition("@")
    if (
        len(email) > 254
        or not 1 <= len(local) <= 64
        or not re.fullmatch(r"[A-Za-z0-9.!#$%&'*+/=?^_{}|~-]+", local)
        or local.startswith(".")
        or local.endswith(".")
        or ".." in local
        or "." not in domain
        or not all(
            re.fullmatch(r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?", label)
            for label in domain.split(".")
        )
    ):
        raise ProtocolError("Enter a valid email address.")


def create_account(tls, name, password, email):
    validate_email(email)
    payload = credentials(name, password) + b"\0".join(
        (name.encode(), AVATAR, email.encode(), b"")
    )
    # Registration closes the connection. Never retry a write automatically.
    try:
        call(tls, CREATE, 1, payload)
    except (OSError, EOFError) as exc:
        raise ProtocolError(
            "Registration result unknown. Check your inbox before retrying."
        ) from exc


def resend_token(tls, name, password):
    call(tls, SEND_TOKEN, 1, credentials(name, password))


def login(tls, name, password, token):
    if token and not re.fullmatch(r"[A-Z0-9]{16}", token):
        raise ProtocolError("Invalid RPCN token format")
    response = call(tls, LOGIN, 1, credentials(name, password) + token.encode() + b"\0")
    identity = response.split(b"\0", 2)
    if len(identity) != 3 or not identity[0] or len(identity[2]) < 8:
        raise ProtocolError("Incomplete RPCN profile")
    tls.friends = Friends(identity[2][8:])


def ticket(tls, number, request):
    service, separator, cookie = request.partition(b"\0")
    if (
        not separator
        or not re.fullmatch(rb"[A-Za-z0-9_-]{1,24}", service)
        or len(cookie) > 1024
    ):
        raise ProtocolError("Invalid service or cookie")
    data = call(
        tls, TICKET, number, service + b"\0" + LENGTH.pack(len(cookie)) + cookie
    )
    if not 4 < len(data) <= 65540 or LENGTH.unpack_from(data)[0] != len(data) - 4:
        raise ProtocolError("Invalid ticket length")
    return data[4:]


def start_game(game, name, read_fd, write_fd, packs=()):
    require_provider()
    env = os.environ.copy()
    for key in ("PSNR_SERVER", "PS3_NET_TRACE", "BUZZ_BOOT_TRACE"):
        env.pop(key, None)
    env.update(BUZZ_OFFLINE="0", PS3_NET_ONLINE="1", PS3_NP_ONLINE_ID=name)
    for key in ("BUZZ_PACK_PEER", "BUZZ_PACK_SLOTS"):
        env.pop(key, None)
    if packs:
        env["BUZZ_PACK_SLOTS"] = ",".join(f"{p.language}{p.number}" for p in packs)
    fds = (read_fd, write_fd)
    if os.name == "nt":
        import msvcrt

        handles = [msvcrt.get_osfhandle(fd) for fd in fds]
        info = subprocess.STARTUPINFO()
        info.lpAttributeList = {"handle_list": handles}
        options = {"startupinfo": info}
    else:
        handles = fds
        options = {"pass_fds": fds}
    env["BUZZ_RPCN_PIPE"] = ",".join(map(str, handles))
    try:
        if os.name == "nt":
            for handle in handles:
                os.set_handle_inheritable(handle, True)
        return subprocess.Popen([str(game)], cwd=game.parent, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, **options)
    finally:
        if os.name == "nt":
            for handle in handles:
                os.set_handle_inheritable(handle, False)


def network_time(tls):
    start = time.monotonic_ns()
    clock = call(tls, TIME, 2, b"")
    if len(clock) != 8 or not any(clock):
        raise ProtocolError("Invalid RPCN network time")
    midpoint = (start + time.monotonic_ns()) // 2
    return int.from_bytes(clock, "little") - midpoint // 1000


def serve(tls, game, name, panel=None):
    offset = network_time(tls) if tls else None
    requests, game_out = os.pipe()
    game_in, replies = os.pipe()
    commands = queue.Queue()
    votes = queue.Queue()

    def read_game():
        with os.fdopen(requests, "rb", buffering=0) as source:
            try:
                while True:
                    (size,) = LENGTH.unpack(exact(source.read, 4))
                    if not 1 <= size <= 1049:
                        break
                    req = exact(source.read, size)
                    if panel and req == b"BQS/restart":
                        panel.restart = True
                        break
                    if req.startswith(b"BQP/vote/"):
                        votes.put(req)
                    else:
                        if req.startswith(b"BQP/"):
                            votes.put(b"reset/" + req.split(b"/")[1])
                        commands.put(req)
            except (OSError, EOFError):
                pass
            finally:
                votes.put(None)
                commands.put(None)

    with os.fdopen(replies, "wb", buffering=0) as output:
        try:
            packs = rpcn_packs.inventory(game) if os.getenv("BUZZ_ONLINE_CUSTOM_PACKS") == "1" else []
            child = start_game(game, name, game_in, game_out, packs)
        finally:
            os.close(game_in)
            os.close(game_out)
        ticks = offset + time.monotonic_ns() // 1000 if offset is not None else 0
        output.write((b"BQSO" if panel else b"RPCN") + struct.pack("<Q", ticks))
        if panel:
            panel.attach(output, name, packs)
        if tls:
            tls.friends.output = output
            for peer, state in tls.friends.roster.items():
                tls.friends.emit(peer, state)
        reader = threading.Thread(target=read_game, daemon=True)
        reader.start()
        number = 2
        # RPCS3 repeats the world announcement every ten seconds. Keep
        # only a recent ID, never message text, and require a local opt-in.
        recent = None
        while child.poll() is None:
            try:
                if panel and tls:
                    panel.refresh(tls)
                readable = tls and (tls.pending() or select.select([tls], [], [], 0)[0])
                if readable:
                    kind, op, _, data = receive(tls)
                    if kind != 2:
                        raise ProtocolError("Unexpected idle RPCN frame")
                    if op == 10:
                        event = retail_world(data)
                        if event:
                            recent = (*event, time.monotonic())
                try:
                    request = commands.get(timeout=0.1)
                except queue.Empty:
                    continue
                if request is None:
                    break
                if panel and request.startswith(b"BQS/"):
                    number += 1
                    tls = panel.command(request[4:], tls, number)
                    name = panel.name
                    if not tls:
                        recent = None
                    continue
                if not tls:
                    continue
                if request.startswith(b"BQI/"):
                    packet = tls.friends.request(name, request[4:])
                    if packet:
                        number += 1
                        op, body = packet
                        try:
                            call(tls, op, number, body)
                        except RequestDenied:
                            print("RPCN declined a friend update.", flush=True)
                    continue
                if request.startswith(b"BQP/"):
                    generation = ""
                    try:
                        generation, lang, slot, peer = (
                            request[4:].decode("ascii").split("/")
                        )
                        if generation.isdecimal() and lang == "avatar" and slot == "0":
                            with rendezvous(sys.modules[__name__], tls, name, peer, 4,
                                            purpose=b"avatar") as room:
                                room.send(b"reselect")
                                if room.receive() != b"reselect":
                                    raise RoomError("Unexpected character response")
                            reply = f"BQP/{generation}/avatar".encode("ascii")
                            output.write(LENGTH.pack(len(reply)) + reply)
                            continue
                        if generation.isdecimal() and lang == "retail" and slot == "0":
                            cached, recent = recent, None
                            result = standard_rematch(tls, name, peer, cached)
                            reply = f"BQP/{generation}/{result}".encode("ascii")
                            output.write(LENGTH.pack(len(reply)) + reply)
                            continue
                        if generation.isdecimal() and lang == "rematch" and slot.isdecimal():
                            world = rematch(sys.modules[__name__], tls, name, peer, int(slot))
                            reply = f"BQP/{generation}/world/{world}".encode("ascii")
                            output.write(LENGTH.pack(len(reply)) + reply)
                            continue
                        if not generation.isdecimal() or not re.fullmatch(
                            r"\d{1,4}(?:,[1-9]\d{2,3}){1,16}", slot
                        ):
                            continue
                        selected, *eligible = map(int, slot.split(","))
                        numbers = set(eligible)
                        chosen = [
                            p
                            for p in packs
                            if p.language.lower() == lang and p.number in numbers
                        ]

                        def publish(state, attempt=generation):
                            reply = f"BQP/{attempt}/{state}".encode("ascii")
                            packet = LENGTH.pack(len(reply)) + reply
                            if output.write(packet) != len(packet):
                                raise ProtocolError("Incomplete lobby response")

                        def choose(reason, ids, room, attempt=generation, send=publish):
                            send(reason + ":" + ",".join(map(str, ids)))
                            prefix = f"BQP/vote/{attempt}/".encode()

                            def check_cancel():
                                while True:
                                    try:
                                        item = votes.get_nowait()
                                    except queue.Empty:
                                        return
                                    if (
                                        item is None
                                        or item == prefix + b"99"
                                        or (
                                            item.startswith(b"reset/")
                                            and int(item[6:]) > int(attempt)
                                        )
                                    ):
                                        raise RoomError("Decision cancelled")

                            room.check_cancel = check_cancel
                            while time.monotonic() < room.deadline:
                                try:
                                    vote = votes.get(timeout=0.15)
                                except queue.Empty:
                                    if tls.pending() or select.select([tls], [], [], 0)[0]:
                                        kind, cmd, _, body = room.read(room.deadline)
                                        if kind != 2 or cmd in (1, 2):
                                            raise RoomError("Peer left")
                                        if cmd == 9:
                                            room.events.append((cmd, body))
                                    continue
                                if vote is None or (
                                    vote.startswith(b"reset/")
                                    and int(vote[6:]) > int(attempt)
                                ):
                                    break
                                if vote.startswith(prefix):
                                    return int(vote[len(prefix) :])
                            raise RoomError("Decision cancelled")

                        slots = rpcn_packs.negotiate(
                            sys.modules[__name__],
                            tls,
                            name,
                            peer,
                            chosen,
                            selected,
                            timeout=10,
                            on_pair=lambda send=publish: send("hold"),
                            choose=choose,
                        )
                        publish(slots)
                        print("RPCN lobby matched packs", slots, flush=True)
                    except (ValueError, ProtocolError, subprocess.TimeoutExpired) as error:
                        if generation.isdecimal():
                            reply = f"BQP/{generation}/failed".encode("ascii")
                            output.write(LENGTH.pack(len(reply)) + reply)
                        print("RPCN lobby cancelled.", type(error).__name__, flush=True)
                    continue
                number += 1
                reply = ticket(tls, number, request)
                packet = LENGTH.pack(len(reply)) + reply
                if output.write(packet) != len(packet):
                    raise ProtocolError("Incomplete game response")
                print("RPCN ticket delivered to Quiz World.")
            except (OSError, EOFError, ProtocolError):
                if not panel or tls is None:
                    raise
                tls.close()
                tls = recent = None
                panel.disconnect("lost")
        if panel and tls:
            tls.close()
        if child.poll() is None:
            child.wait()
        if panel:
            reader.join(timeout=1)
        return child.returncode


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument(
        "--probe", action="store_true", help="Check TLS and protocol without an account"
    )
    mode.add_argument("--game", type=Path, help="Start a local RPCN-enabled build")
    mode.add_argument(
        "--launcher",
        nargs="?",
        const="",
        help="Open the RPCN account window, optionally with a game executable",
    )
    if len(sys.argv) == 1 and getattr(sys, "frozen", False):
        launcher = Path(sys.executable)
        suffix = "-Packs" if launcher.stem == "BuzzOnline-Packs" else ""
        game = launcher.with_name(
            "BuzzRPCN" + suffix + (".exe" if os.name == "nt" else "")
        )
        args = parser.parse_args(["--launcher", str(game)])
    else:
        args = parser.parse_args()
    if args.launcher is not None:
        from rpcn_window import run

        return run(
            sys.modules[__name__],
            Path(args.launcher).resolve() if args.launcher else None,
        )
    if args.game:
        game = args.game.resolve(strict=True)
        if not game.is_file() or not (game.parent / "runtime" / "EBOOT.elf").is_file():
            raise ProtocolError("Select the rebuilt game beside its prepared runtime")
        if not sys.stdin.isatty():
            raise ProtocolError("Use an interactive terminal for local login")
        require_provider()
        name = input("RPCN ID: ").strip()
        print("Experimental. Connect only with a dedicated RPCN account.")
        password = getpass.getpass("RPCN password (never PSN): ")
        token = getpass.getpass("RPCN token (if required): ").strip()
    with connect() as tls:
        hello(tls)
        print(f"{HOST}: {tls.version()}, RPCN protocol {VERSION}")
        if args.probe:
            return 0
        login(tls, name, password, token)
        del password, token
        print("RPCN login successful. Starting Quiz World.")
        return serve(tls, game, name)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ProtocolError, OSError, EOFError) as error:
        sys.exit("RPCN request failed. Check your settings and connection.")

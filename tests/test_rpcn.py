"""Offline RPCN framing and guest adapter tests. No real credentials or service."""

import io
import os
import socket
import struct
import sys
import threading
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import rpcn
import rpcn_social
import rpcn_service


class Stream:
    def __init__(self, packets):
        self.input = io.BytesIO(packets)
        self.sent = []

    def recv(self, n):
        return self.input.read(min(n, 3))

    def sendall(self, data):
        self.sent.append(data)


def frame(kind, op, seq, data):
    return struct.pack("<BHIQ", kind, op, len(data) + 15, seq) + data


class Tests(unittest.TestCase):
    def test_retail_world(self):
        from rpcn_rooms import pb, wrapped

        def packet(data, title=b"NPWR00540_00", extra=b""):
            body = pb(1, title) + wrapped(3, 1) + pb(4, b"") + pb(8, data) + extra
            return b"Player\0" + rpcn.LENGTH.pack(len(body)) + body

        msg = b"12\nplayer\nsession\n345\nx\ny\n0\n\0"
        self.assertEqual(rpcn.retail_world(packet(msg)), ("player", 345))
        with patch.object(rpcn, "rendezvous") as connect:
            now = rpcn.time.monotonic()
            self.assertEqual(rpcn.standard_rematch(None, "Alice", "Player",
                                                  ("player", 345, now)), "world/345")
            connect.assert_not_called()
            room = connect.return_value.__enter__.return_value
            room.receive.return_value = b"standard"
            self.assertEqual(rpcn.standard_rematch(None, "Alice", "Player",
                                                  ("player", 345, now - 20)), "paired")
            def announce():
                observe = connect.call_args.kwargs["on_message"]
                observe(packet(msg))
                connect.call_args.kwargs["cancel"]()
            room.receive.side_effect = announce
            self.assertEqual(rpcn.standard_rematch(None, "Alice", "Player",
                                                  ("other", 77, now)), "world/345")
        for bad in (packet(msg, b"OTHER"), packet(msg, extra=pb(6, b"Subject")),
                    packet(msg.replace(b"player", b"stranger")),
                    packet(msg.replace(b"12", b"14")), packet(msg)[:-1],
                    packet(msg, extra=pb(8, msg)), packet(msg.replace(b"345", b"0")),
                    packet(msg.replace(b"345", b"16777216")), b""):
            self.assertIsNone(rpcn.retail_world(bad))

    def test_fragmented(self):
        sock = Stream(bytes.fromhex("03000013000000000000000000000022000000"))
        rpcn.hello(sock)
        self.assertFalse(sock.sent)
        for data in (
            frame(3, 0, 0, b"\0" * 4),
            frame(1, 0, 0, b"\x22\0\0\0"),
            b"x" * 15,
            b"",
        ):
            with self.assertRaises((rpcn.ProtocolError, EOFError)):
                rpcn.hello(Stream(data))

    def test_login(self):
        sock = Stream(
            frame(2, 10, 5, b"") + frame(1, 0, 1, b"\0Player\0URL\0" + bytes(24))
        )
        rpcn.login(sock, "Player", "sample-only", "")
        self.assertNotIn(b"sample-only", sock.sent[0])
        self.assertEqual(len(sock.sent[0][15:].split(b"\0")[1]), 64)
        with self.assertRaisesRegex(rpcn.ProtocolError, "Already signed"):
            rpcn.login(Stream(frame(1, 0, 1, b"\6")), "Player", "sample-only", "")

    def test_friend_presence(self):
        presence = rpcn.CONTEXT + b"title\0\0\0" + rpcn.LENGTH.pack(3) + b"abc"
        roster = rpcn.LENGTH.pack(1) + b"Friend\0\1" + presence + bytes(12)
        friends = rpcn.Friends(roster)
        self.assertEqual(friends.roster, {b"Friend": (1, b"abc")})
        friends.output = io.BytesIO()
        friends.update(8, bytes(9) + b"Friend\0")
        self.assertEqual(friends.roster[b"Friend"], (0, b""))
        friends.update(11, b"Friend\0" + presence)
        self.assertTrue(friends.output.getvalue().endswith(b"BQI/\1Friend\0abc"))
        friends.update(7, b"Friend\0")
        friends.update(11, b"Friend\0" + presence)
        self.assertFalse(friends.roster)
        with self.assertRaises(rpcn.ProtocolError):
            rpcn.Friends(roster[:-13])
        op, packet = friends.request("Player", b"Pabc")
        self.assertEqual(op, 51)
        self.assertEqual(rpcn.fields(rpcn.unpack(packet[12:]))[4], [b"abc"])
        self.assertIsNone(friends.request("Player", b"Pabc"))

    def test_manage_friends(self):
        def group(*names):
            return rpcn.LENGTH.pack(len(names)) + b"".join(n+b"\0" for n in names)
        friends = rpcn.Friends(group()+group(b"Dan")+group(b"Ada")+group(b"Eve"))
        self.assertEqual(friends.snapshot(), [("Ada", "incoming", 0), ("Dan", "sent", 0)])
        sock = Stream(frame(2, 6, 0, b"\1Ada\0")+frame(1, 8, 2, b"\0")
                      + frame(1, 9, 3, b"\0")+frame(1, 9, 4, b"\0")
                      + frame(1, 8, 5, b"\0")+frame(1, 9, 6, b"\0"))
        sock.friends = friends
        for seq, (action, peer) in enumerate([("accept", "Ada"), ("cancel", "Dan"),
                                              ("remove", "Ada"), ("add", "Bob")], 2):
            friends.change(sock, seq, "Me1", action, peer)
            self.assertEqual(sock.sent[-1][15:], peer.encode()+b"\0")
            if seq == 2:
                self.assertEqual(friends.roster[b"Ada"], (9, b""))
        self.assertEqual(friends.snapshot(), [("Bob", "sent", 0)])
        friends.update(5, b"Jim\0")
        friends.change(sock, 6, "Me1", "decline", "Jim")
        for action, peer in [("accept","Jim"), ("add","bob"), ("add","ME1"),
                             ("add","eve"), ("remove","Bob"), ("add","bad\nname")]:
            with self.assertRaises(rpcn.FriendInputError):
                friends.change(sock, 7, "Me1", action, peer)
        self.assertEqual(len(sock.sent), 5)
        friends.update(6, b"\1BOB\0")
        self.assertEqual(friends.snapshot(), [("BOB", "friend", 9)])
        friends.update(7, b"BOB\0")
        self.assertEqual(friends.snapshot(), [])

    def test_friend_worker(self):
        sock = Stream(frame(1, 8, 101, b"\x1a") + frame(1, 8, 102, b"\0"))
        sock.pending = lambda: False
        sock.friends = rpcn.Friends(bytes(16))
        commands, events = rpcn.queue.Queue(), rpcn.queue.Queue()
        for op in [("add", "Ada"), ("add", "Bob"), ("play", "")]:
            commands.put(op)
        with patch.object(rpcn.select, "select", return_value=([], [], [])):
            self.assertEqual(rpcn.friend_session(sock, "Me1", commands, events), "play")
        self.assertEqual(events.get_nowait(), ("friends", []))
        self.assertIn("not found", events.get_nowait()[1])
        self.assertEqual(events.get_nowait()[0], "sent")
        self.assertEqual(events.get_nowait(), ("friends", [("Bob", "sent", 0)]))

    def test_localizable_friend_events(self):
        sock = Stream(frame(1, 8, 101, b"\x1a") + frame(1, 8, 102, b"\0"))
        sock.pending = lambda: False
        sock.friends = rpcn.Friends(bytes(16))
        commands, events = rpcn.queue.Queue(), rpcn.queue.Queue()
        for op in [("add", "Ada"), ("add", "Bob"), ("logout", "")]:
            commands.put(op)
        with patch.object(rpcn.select, "select", return_value=([], [], [])):
            result = rpcn.friend_session(sock, "Me1", commands, events, structured=True)
        self.assertEqual(result, "logout")
        self.assertEqual(events.get_nowait(), ("friends", []))
        self.assertEqual(events.get_nowait(), ("denied", 0x1a))
        self.assertEqual(events.get_nowait(), ("done", "add"))
        self.assertEqual(events.get_nowait(), ("friends", [("Bob", "sent", 0)]))

    def test_party_information_uses_identity_not_local_slot(self):
        from types import SimpleNamespace
        def pack(number):
            return SimpleNamespace(language="POL", number=number, identifier=lambda: SimpleNamespace(hex="a" * 32))
        sock = Stream(frame(1, 51, 11, b"\0"))
        sock.friends = rpcn.Friends(bytes(16))
        sender = rpcn_social.Panel()
        sender.attach(io.BytesIO(), "Alice", [pack(103)])
        sender.command(b"activity\0lobby\0pol103", sock, 11)
        note = sock.friends.activity
        self.assertIn(b"a"*32, note)
        presence = rpcn.CONTEXT + b"title\0\0" + note + bytes(5)
        sock.friends = rpcn.Friends(rpcn.LENGTH.pack(1) + b"Alice\0\1" + presence + bytes(12))
        for installed, expected in (([pack(107)], b"pol107"), ([], b"?"), ([pack(108),pack(109)], b"?")):
            out = io.BytesIO()
            panel = rpcn_social.Panel()
            panel.attach(out, "Bob", installed)
            panel.refresh(sock)
            self.assertIn(b"lobby\0" + b"1\0" + expected, out.getvalue())
        sock.friends.update(8, bytes(9) + b"Alice\0")
        self.assertNotIn(b"Alice", sock.friends.activities)

    def test_social_restart_reopens_clean_pipes(self):
        launches = []

        class FakeGame:
            returncode = 0

            def poll(self):
                return None

            def wait(self):
                pass

        def start(game, name, incoming, outgoing, packs):
            launches.append(name)
            reader = os.dup(incoming)
            writer = os.dup(outgoing)

            def exchange():
                with os.fdopen(reader, "rb") as source, os.fdopen(writer, "wb") as target:
                    if source.read(12) == b"BQSO" + bytes(8) and len(launches) == 1:
                        command = b"BQS/restart"
                        target.write(rpcn.LENGTH.pack(len(command)) + command)
            threading.Thread(target=exchange, daemon=True).start()
            return FakeGame()

        with patch.object(rpcn_service, "compatible", return_value=True), \
                patch.object(rpcn.rpcn_packs, "inventory", return_value=[]), \
                patch.object(rpcn, "start_game", start):
            self.assertEqual(rpcn_service.play(Path("example")), 0)
        self.assertEqual(launches, ["PS3Player", "PS3Player"])

    def test_social_create_and_resend(self):
        output = io.BytesIO()
        panel = rpcn_social.Panel()
        panel.attach(output, "PS3Player")
        with patch.object(rpcn_social, "store", return_value={}), \
                patch.object(rpcn, "connect") as connect, patch.object(rpcn, "hello"), \
                patch.object(rpcn, "create_account") as create, patch.object(rpcn, "resend_token") as resend:
            body = b"\0Alice\0test-only\0\0user@example.org\0" + b"0"
            panel.command(b"create" + body, None, 1)
            panel.command(b"resend" + body, None, 2)
            create.assert_called_once_with(connect.return_value, "Alice", "test-only", "user@example.org")
            resend.assert_called_once_with(connect.return_value, "Alice", "test-only")
        self.assertIn(b"BQS/created", output.getvalue())
        self.assertIn(b"BQS/resent", output.getvalue())
        self.assertNotIn(b"test-only", output.getvalue())

    def test_social_login_logout_and_saved_profile(self):
        output = io.BytesIO()
        panel = rpcn_social.Panel()
        panel.attach(output, "PS3Player")
        saved = {}
        def store(value=None):
            if value is not None:
                saved.clear()
                if value:
                    saved.update(rpcn_social.json.loads(value))
                return True
            return dict(saved)

        with patch.object(rpcn_social, "store", store), patch.object(rpcn, "connect") as connect, \
                patch.object(rpcn, "hello"), patch.object(rpcn, "login") as login, \
                patch.object(rpcn, "network_time", return_value=42):
            tls = connect.return_value
            tls.friends = rpcn.Friends(bytes(16))
            self.assertIs(panel.command(b"login\0Alice\0hidden-test\0ABCDEFGHIJKLMNOP\0\0" + b"1", None, 3), tls)
            self.assertEqual(saved["name"], "Alice")
            self.assertIsNone(panel.command(b"logout\0Alice", tls, 4))
            tls.close.assert_called_once()
            panel.command(b"profile", None, 5)
            self.assertIn(b"profile\0Alice", output.getvalue())
            self.assertIs(panel.command(b"login\0Alice\0\0\0\0" + b"1", None, 6), tls)
            login.assert_called_with(tls, "Alice", "hidden-test", "ABCDEFGHIJKLMNOP")
            panel.command(b"logout", tls, 7)
            panel.command(b"forget", None, 8)
            self.assertFalse(saved)
            self.assertNotIn(b"hidden-test", output.getvalue())
            self.assertNotIn(b"ABCDEFGHIJKLMNOP", output.getvalue())

    def test_social_requests_and_notifications(self):
        output = io.BytesIO()
        panel = rpcn_social.Panel()
        panel.attach(output, "Alice")
        sock = Stream(frame(1, 8, 3, b"\0") + frame(1, 9, 4, b"\0") +
                      frame(1, 8, 5, b"\0") + frame(1, 9, 6, b"\0") + frame(1, 9, 7, b"\0"))
        sock.friends = rpcn.Friends(bytes(16))
        for seq, action in enumerate(("add", "cancel", "accept", "remove", "decline"), 3):
            if action in ("accept", "decline"):
                sock.friends.update(5, b"Bob\0")
                panel.refresh(sock)
            self.assertIs(panel.command(action.encode() + b"\0Bob", sock, seq), sock)
            panel.refresh(sock)
        self.assertEqual(output.getvalue().count(b"BQS/done"), 5)
        for kind in (b"incoming", b"friend", b"sent"):
            self.assertIn(b"BQS/row\0Bob\0" + kind, output.getvalue())
        self.assertEqual(sock.friends.snapshot(), [])

    def test_invite_exchange(self):
        a, b = rpcn.Friends(bytes(16)), rpcn.Friends(bytes(16))
        a.roster[b"Bob"] = b.roster[b"Alice"] = (1, b"")
        b.output = io.BytesIO()
        data = b"0\nAlice\nsession\n345\nPOL\n1.02\n0\n\0"
        op, packet = a.request("Alice", b"MBob\0" + data)
        self.assertEqual(op, 29)
        request = rpcn.fields(rpcn.unpack(packet))
        self.assertEqual(request[2], [b"Bob"])
        msg, = request[1]
        body = rpcn.LENGTH.pack(len(msg)) + msg
        b.update(10, b"Mallory\0" + body)
        b.update(10, b"Alice\0" + body.replace(b"Alice", b"Other"))
        b.update(10, b"Alice\0" + body.replace(rpcn.CONTEXT, b"BCES00647_00"))
        self.assertFalse(b.output.getvalue())
        b.update(10, b"Alice\0" + body)
        self.assertEqual(b.output.getvalue()[4:], b"BQI/\2Alice\0" + data)
        self.assertIsNone(a.request("Alice", b"MOther\0" + data))
        for bad in (b"12" + data[1:], b"14" + data[1:], data + b"x",
                    data.replace(b"345", b"invalid"), data.replace(b"POL", bytes(64))):
            self.assertIsNone(a.request("Alice", b"MBob\0" + bad))

    def test_create_and_resend(self):
        for name in ("MarekWest", "KubaNorth"):
            email = f"{name.lower()}@example.org"
            create = Stream(frame(1, 2, 1, b"\0"))
            rpcn.create_account(create, name, "test password", email)
            self.assertEqual(len(create.sent), 1)
            fields = create.sent[0][15:].split(b"\0")
            self.assertEqual(fields[0], name.encode())
            self.assertRegex(fields[1], rb"^[0-9A-F]{64}$")
            self.assertEqual(
                fields[2:], [name.encode(), rpcn.AVATAR, email.encode(), b""]
            )
            self.assertNotIn(b"test password", create.sent[0])
            self.assertEqual(create.sent[0], frame(0, 2, 1, b"\0".join(fields)))
            resend = Stream(frame(1, 4, 1, b"\0"))
            rpcn.resend_token(resend, name, "test password")
            self.assertEqual(
                resend.sent, [frame(0, 4, 1, b"\0".join(fields[:2]) + b"\0")]
            )

    def test_creation_rejected(self):
        for reason, message in (
            (4, "rate limit"),
            (11, "taken"),
            (12, "provider"),
            (13, "already registered"),
        ):
            stream = Stream(frame(1, 2, 1, bytes([reason])))
            with self.assertRaisesRegex(rpcn.ProtocolError, message):
                rpcn.create_account(stream, "Player", "sample", "test@example.org")
            self.assertEqual(len(stream.sent), 1)
        stream = Stream(b"")
        with self.assertRaisesRegex(rpcn.ProtocolError, "unknown"):
            rpcn.create_account(stream, "Player", "sample", "test@example.org")
        self.assertEqual(len(stream.sent), 1)

    def test_bad_input_never_sent(self):
        stream = Stream(b"")
        for email in ("", "user", "a@b@c.com", "a@foo..com", "a@foo.org\0x"):
            with self.assertRaises(rpcn.ProtocolError):
                rpcn.create_account(stream, "Player", "sample", email)
        for name in ("ab", "123", "aa\0zz", "abc" * 6):
            with self.assertRaises(rpcn.ProtocolError):
                rpcn.create_account(stream, name, "sample", "test@example.org")
        self.assertFalse(stream.sent)

    def test_ticket(self):
        for response in (
            frame(1, 28, 2, b"\0" + struct.pack("<I", 9) + b"123"),
            frame(1, 28, 3, b"\0" + struct.pack("<I", 3) + b"123"),
            frame(1, 28, 2, b"\x03"),
        ):
            with self.assertRaises(rpcn.ProtocolError):
                rpcn.ticket(Stream(response), 2, b"example\0")
        sock = Stream(frame(1, 28, 2, b"\0" + struct.pack("<I", 3) + b"123"))
        self.assertEqual(rpcn.ticket(sock, 2, b"example\0a\0b"), b"123")
        self.assertEqual(sock.sent[0], frame(0, 28, 2, b"example\0\3\0\0\0a\0b"))

    @unittest.skipUnless(
        os.getenv("BUZZ_RPCN_TEST"), "set BUZZ_RPCN_TEST to the C++ test executable"
    )
    def test_guest(self):
        for drop in (False, True):
            with self.subTest(drop=drop), patch.dict(os.environ):
                os.environ["BUZZ_REVIVAL_IPV4"] = "192.0.2.42"
                os.environ.pop("BUZZ_ONLINE_DISABLED", None)
                os.environ.pop("BUZZ_RPCN_TEST_DROP", None)
                if drop:
                    os.environ["BUZZ_RPCN_TEST_DROP"] = "1"
                self.guest_session(drop)

    def guest_session(self, drop):
        service = b"EP9000-BCES00440_00"

        def node(tag, data):
            return struct.pack(">HH", tag, len(data)) + data

        fields = b"".join(
            node(tag, service.ljust(24, b"\0") if i == 8 else bytes(n))
            for i, (tag, n) in enumerate(
                zip(
                    [8, 1, 7, 7, 2, 4, 8, 4, 8, 1, 0, 0],
                    [20, 4, 8, 8, 8, 32, 4, 4, 24, 4, 0, 0],
                )
            )
        )
        # Structural fixture for the local memory adapter only.
        payload = node(0x3000, fields) + node(0x3002, b"test")
        fixture = struct.pack(">II", 0x21010000, len(payload)) + payload

        if drop:
            fixture = fixture[:-1]  # a truncated ticket must take NP offline

        class LocalSocket:
            def __init__(self, s):
                self.recv, self.sendall, self.fileno = s.recv, s.sendall, s.fileno

            def pending(self):
                return 0

        client, server = socket.socketpair()
        with client, server:
            server.settimeout(5)
            requests = []

            def run():
                requests.append(rpcn.receive(server))
                server.sendall(
                    frame(1, 37, 2, b"\0" + struct.pack("<Q", 63000000000000000))
                )
                requests.append(rpcn.receive(server))
                server.sendall(
                    frame(1, 28, 3, b"\0" + struct.pack("<I", len(fixture)) + fixture)
                )

            thread = threading.Thread(target=run, daemon=True)
            thread.start()
            sock = LocalSocket(client)
            sock.friends = rpcn.Friends(bytes(16))
            sock.friends.roster[b"Friend"] = (1, b"online")
            self.assertEqual(
                rpcn.serve(
                    sock,
                    Path(os.environ["BUZZ_RPCN_TEST"]).resolve(),
                    "Player",
                ),
                0,
            )
            thread.join(5)
            self.assertEqual(
                requests, [(0, 37, 2, b""), (0, 28, 3, service + b"\0\3\0\0\0abc")]
            )


if __name__ == "__main__":
    unittest.main()

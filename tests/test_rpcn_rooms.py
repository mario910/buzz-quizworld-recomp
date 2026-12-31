"""Matching2 protocol fixtures. No live RPCN accounts."""

import struct
import sys
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import rpcn
import rpcn_rooms as rr
from rpcn_rooms import pb


def packet(data):
    return struct.pack("<I", len(data)) + data


class RoomTests(unittest.TestCase):
    def test_rematch_world(self):
        for world in (73, 123456, 0xFFFFFF):
            wire = b"world/" + struct.pack("<I", world)
            with patch.object(rr, "rendezvous") as connect:
                room = connect.return_value.__enter__.return_value
                room.me, room.peer = b"alice", b"bob"
                room.receive.return_value = b"joined"
                self.assertEqual(rr.rematch(rpcn, None, "Alice", "Bob", world), world)
                room.send.assert_called_once_with(wire)
                room.me, room.peer = room.peer, room.me
                room.receive.return_value = wire
                self.assertEqual(rr.rematch(rpcn, None, "Bob", "Alice", 0), world)
                room.send.assert_called_with(b"joined")

    def test_rematch_invalid_or_stale_response(self):
        with patch.object(rr, "rendezvous") as connect:
            room = connect.return_value.__enter__.return_value
            room.me, room.peer = b"bob", b"alice"
            for data in (b"joined", b"world/", b"world/" + bytes(4),
                         b"world/" + struct.pack("<I", 1 << 24), b"offer/abcd"):
                room.receive.return_value = data
                with self.assertRaises(rr.RoomError):
                    rr.rematch(rpcn, None, "Bob", "Alice", 0)
            room.send.assert_not_called()

    def test_numeric_fields(self):
        for value in (0, 1, 127, 128, 65537, 2**64 - 1):
            self.assertEqual(rr.one(pb(2, value), 2, int), value)
        for data in (b"", b"\x08\x80", b"\x0a\x01", pb(1, 1) * 2, b"\0"):
            with self.assertRaises(rr.RoomError):
                rr.one(data, 1, int)

    def test_rematch_announcement_during_discovery(self):
        def notice(sender, number):
            data = f"12\n{sender}\ngame\n{number}\nPOL\n1.02\n0\n".encode()
            body = pb(1, b"NPWR00540_00") + rr.wrapped(3, 1) + pb(4, b"") + pb(8, data)
            return 2, 10, 0, sender.encode() + b"\0" + packet(body)

        for name, peer in [("Alice", "Bob"), ("Bob", "Alice")]:
            tls = Mock()
            replies = [
                (1, 12, 201, b"\0\x01\0\x01\0"),
                notice("Someone", 81),
                (1, 13, 202, b"\0" + struct.pack("<II", 1, 65537)),
                notice(peer, 72),
            ]
            if name < peer:
                replies.extend([
                    (1, 14, 203, b"\0" + packet(pb(1, pb(4, 11)))),
                    (1, 16, 204, b"\0" + struct.pack("<Q", 11)),
                ])
            else:
                replies.append((1, 17, 203, b"\0" + packet(b"")))
            with patch.object(rpcn, "receive", side_effect=replies), patch.object(rr.time, "sleep"):
                self.assertEqual(rpcn.standard_rematch(tls, name, peer, None), "world/72")
            commands = [rpcn.HEADER.unpack_from(c.args[0])[1] for c in tls.sendall.call_args_list]
            self.assertEqual(commands, [12, 13, 14, 16] if name < peer else [12, 13, 17])

    def test_no_direct_message_to_unknown_player(self):
        tls = Mock()
        replies = iter(
            [
                (1, 12, 201, b"\0\x01\0\x01\0"),
                (1, 13, 202, b"\0" + struct.pack("<II", 1, 65537)),
                (1, 14, 203, b"\0" + packet(pb(1, pb(4, 11)))),
                (1, 16, 204, b"\0" + struct.pack("<Q", 11)),
            ]
        )
        with (
            patch.object(rpcn, "receive", side_effect=replies),
            patch.object(rr.Room, "event", side_effect=rr.RoomError("timeout")),
            self.assertRaises(rr.RoomError),
            rr.rendezvous(rpcn, tls, "Alice", "Bob", 5),
        ):
            self.fail("unexpected match")
        commands = [
            rpcn.HEADER.unpack_from(c.args[0])[1] for c in tls.sendall.call_args_list
        ]
        self.assertEqual(commands, [12, 13, 14, 16])

    def test_unrelated_owner(self):
        fake = pb(3, pb(6, 123) + pb(12, pb(1, b"Chris")))
        room = rr.Room(rpcn, Mock(), "Bob", "Alice", 5)
        with (
            patch.object(
                room,
                "request",
                side_effect=[
                    b"\1\0\1\0",
                    struct.pack("<II", 1, 65537),
                    packet(fake),
                    rr.RoomError("timeout"),
                ],
            ) as request,
            patch.object(rr.time, "sleep"),
            self.assertRaises(rr.RoomError),
        ):
            room.open()
        self.assertEqual([c.args[0] for c in request.call_args_list], [12, 13, 17, 17])

    def test_room_scope(self):
        room = rr.Room(rpcn, Mock(), "Alice", "Bob", 5)
        room.id = 123
        room.remote = 19

        def notice(rid, mid, name):
            data = pb(4, pb(1, name)) + pb(5, rr.MARKER + name)
            return struct.pack("<QH", rid, mid) + packet(data)

        with patch.object(
            room,
            "event",
            side_effect=[
                notice(456, 19, b"Bob"),
                notice(123, 1, b"Bob"),
                notice(123, 19, b"Chris"),
                notice(123, 19, b"BOB"),
            ],
        ) as event:
            self.assertEqual(room.receive(), b"BOB")
            self.assertEqual(event.call_count, 4)
        with patch.object(room, "request") as send:
            room.send(b"offer")
            op, body = send.call_args.args
            self.assertEqual(op, 26)
            self.assertEqual(rr.one(rr.one(body, 2), 1, int), 2)
            self.assertEqual(rr.one(rr.one(body, 3), 1, int), 19)


if __name__ == "__main__":
    unittest.main()

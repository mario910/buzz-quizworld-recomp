"""Offline checks for the two-player RPCN launcher."""

import sys
import tempfile
import unittest
import uuid
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import rpcn
import rpcn_packs as rp


class Packs(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.game = Path(tmp.name) / "game.exe"

    def pack(self, number=103, text=b"question", key=None, title="BCES00647"):
        folder = (
            self.game.parent / f"runtime/dev_hdd0/game/{title}/USRDIR/PACK{number:04d}"
        )
        folder.mkdir(parents=True, exist_ok=True)
        path = folder / f"POLPACK{number:04d}.edat"
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr("POL/NAMEDTEXT/default.hst", b"title")
            archive.writestr("POL/SCRIPTS/GENERATED/roundsetup.clu", b"script")
            archive.writestr("POL/ROUNDS/one.hst", text)
            if key:
                archive.writestr("PACK.UUID", key)
        return rp.Pack(number, "POL", path)

    def test_relocated_script_compares_used_constants(self):
        def script(*values):
            proto = rp.clu.Proto()
            proto.consts = list(values)
            proto.code = [1 | ((len(values) - 1) << 14), 30]
            return rp.canonical_script(rp.clu.dump(proto))

        self.assertEqual(script(101), script(103, 107, 101))
        self.assertNotEqual(script(101), script(103, 107, 102))

    def test_missing_constant_reports_pack_error(self):
        proto = rp.clu.Proto()
        proto.code = [1, 30]
        with self.assertRaises(rp.PackError):
            rp.canonical_script(rp.clu.dump(proto))

    def test_mixed_conflict_has_same_reason_on_both_clients(self):
        shared = (b"shared", b"v1")
        a = {101: (b"first", b"v1"), 105: shared}
        b = {103: (b"first", b"v2"), 104: (b"second", b"v1"), 108: shared}
        self.assertEqual(rp.decide(a, b, 101, 104), ("missing", [shared]))
        self.assertEqual(rp.decide(b, a, 104, 101), ("missing", [shared]))

    def test_inventory(self):
        pack = self.pack()
        self.pack(100)
        self.assertEqual(rp.inventory(self.game), [pack])
        self.pack(title="BCES00195")
        self.assertEqual(rp.inventory(self.game), [])

    def test_hash_and_id(self):
        before = self.pack().identity()
        after = self.pack(text=b"changed!").identity()
        self.assertEqual(before[:18], after[:18])
        self.assertNotEqual(before[18:], after[18:])
        key = uuid.uuid4()
        self.assertEqual(self.pack(key=str(key)).identity()[2:18], key.bytes)
        with self.assertRaises(rp.PackError):
            self.pack(key="broken").identity()
        for other in (before[:-1], before + before, b""):
            with self.assertRaises(rp.PackError):
                rp.parse(other)
        self.assertEqual(
            rp.decide(rp.parse(before), rp.parse(after), 103, 103)[0], "version"
        )

    def test_shared(self):
        a, b, c = [self.pack(i, key=str(uuid.uuid4())) for i in (101, 102, 103)]
        ours = rp.parse(rp.offer([a, b, c]))
        theirs = {109: ours[101], 103: ours[103]}
        self.assertEqual(rp.decide(ours, theirs, 101, 109), ("match", [ours[101]]))
        self.assertEqual(rp.decide(ours, theirs, 102, 109)[0], "missing")
        self.assertEqual(rp.decide(ours, theirs, 101, 103)[0], "different")
        self.assertEqual(rp.decide(ours, theirs, 0, 103)[0], "mode")
        self.assertEqual(rp.decide(ours, theirs, 0, 0)[1], sorted(theirs.values()))
        with self.assertRaises(rp.PackError):
            rp.offer([a, a])

    def test_incompatible_language_sends_only_hello(self):
        from unittest.mock import patch

        with patch.object(rp, "rendezvous") as context:
            room = context.return_value.__enter__.return_value
            room.receive.return_value = b"HITA" + b"x" * 16
            with self.assertRaises(rp.PackError):
                rp.negotiate(rpcn, None, "Self", "Peer", [self.pack()], False)
            room.send.assert_called_once()

    def test_unanimous_standard_after_split_vote(self):
        import hashlib
        from unittest.mock import patch

        packs = [self.pack(i, key=str(uuid.uuid4())) for i in (121, 144)]
        nonce = b"m" * 16
        reasons = []

        def choose(reason, ids, room):
            reasons.append(reason)
            self.assertEqual(sorted(ids), [121, 144])
            return 0

        with (
            patch.object(rp.secrets, "token_bytes", return_value=nonce),
            patch.object(rp, "rendezvous") as context,
        ):
            room = context.return_value.__enter__.return_value
            room.receive.side_effect = [
                b"HPOL" + b"x" * 16,
                b"O" + nonce + (144).to_bytes(2, "big") + rp.offer(packs),
                b"V" + nonce + bytes([0, 1]),
                b"V" + nonce + bytes([1, 0]),
                b"A" + nonce + hashlib.sha256(b"").digest(),
            ]
            self.assertEqual(
                rp.negotiate(rpcn, None, "Alice", "Bob", packs, 121, choose=choose),
                "standard",
            )
            self.assertEqual(reasons, ["different", "again"])

    def test_disjoint_packs_never_default_to_standard(self):
        from unittest.mock import patch

        a, b = [self.pack(i, key=str(uuid.uuid4())) for i in (101, 102)]
        nonce = b"m" * 16
        with (
            patch.object(rp.secrets, "token_bytes", return_value=nonce),
            patch.object(rp, "rendezvous") as context,
        ):
            room = context.return_value.__enter__.return_value
            room.receive.side_effect = [
                b"HPOL" + b"x" * 16,
                b"O" + nonce + bytes(2) + rp.offer([b]),
            ]
            with self.assertRaises(rp.PackError):
                rp.negotiate(rpcn, None, "Alice", "Bob", [a], 0)
            self.assertEqual(room.send.call_count, 2)

    def test_handshake(self):
        import hashlib
        from unittest.mock import patch

        a, b = self.pack(), self.pack(105)
        nonce = b"m" * 16
        remote = b"r" * 16
        with (
            patch.object(rp.secrets, "token_bytes", return_value=nonce),
            patch.object(rp, "rendezvous") as context,
        ):
            room = context.return_value.__enter__.return_value
            for echo in [b"x" * 16, nonce]:
                room.receive.side_effect = [
                    b"HPOL" + remote,
                    b"O" + echo + bytes(2) + rp.offer([a]),
                    b"A" + nonce + hashlib.sha256(rp.offer([a])[2:]).digest(),
                ]
                if echo != nonce:
                    with self.assertRaises(rp.PackError):
                        rp.negotiate(rpcn, None, "Self", "Peer", [a, b], False)
                else:
                    self.assertEqual(
                        rp.negotiate(rpcn, None, "Self", "Peer", [a, b], False), "103"
                    )


if __name__ == "__main__":
    unittest.main()

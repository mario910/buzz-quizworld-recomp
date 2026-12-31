"""No live service or user profile is needed for these checks."""
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import online_package
import rpcn


class FeatureTests(unittest.TestCase):
    @patch.dict(os.environ, {}, clear=True)
    def test_provider_and_emergency_stop(self):
        for value in ("", "0.0.0.0", "224.1.1.1", "1.02.3.4", "1.2.3.4:5", "secret-value"):
            os.environ["BUZZ_REVIVAL_IPV4"] = value
            with self.assertRaises(rpcn.ProtocolError) as error:
                rpcn.require_provider()
            self.assertNotIn("secret-value", str(error.exception))
        os.environ["BUZZ_REVIVAL_IPV4"] = "192.0.2.42"
        rpcn.require_provider()
        os.environ["BUZZ_ONLINE_DISABLED"] = "1"
        with patch.object(rpcn.socket, "create_connection") as tcp:
            for operation in (rpcn.connect, rpcn.require_provider):
                with self.assertRaisesRegex(rpcn.ProtocolError, "disabled"):
                    operation()
            tcp.assert_not_called()

    @patch.dict(os.environ, {}, clear=True)
    @patch.object(rpcn, "_next_connection", 0)
    def test_failed_connection_cooldown(self):
        with patch.object(rpcn.socket, "create_connection", side_effect=OSError) as tcp, \
             patch.object(rpcn.time, "monotonic", side_effect=[100, 102, 103]):
            with self.assertRaises(OSError):
                rpcn.connect()
            with self.assertRaisesRegex(rpcn.ProtocolError, "reconnecting"):
                rpcn.connect()
            with self.assertRaises(OSError):
                rpcn.connect()
            self.assertEqual(tcp.call_count, 2)

    def test_source_inventory(self):
        for path in ("port/rpcn_bridge.cpp", "port/online_config.h", "tools/rpcn.py",
                     "tools/rpcn-server.crt", "tools/build_rpcn.py", "preparation/src/rpcn.cpp"):
            self.assertFalse(online_package.include_source(path, False))
            self.assertTrue(online_package.include_source(path, True))
        for path in ("cmake/BuzzOnline.cmake", "port/main.cpp", "tools/build_piper.py"):
            self.assertTrue(online_package.include_source(path, False))

    def test_stale_binaries(self):
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            wizard = folder / "BuzzSetup"
            wizard.write_bytes(b"offline")
            online_package.check_wizard(wizard, False)
            for encoding in ("ascii", "utf-16le"):
                wizard.write_bytes("BuzzRpcnService".encode(encoding))
                online_package.check_wizard(wizard, True)
                with self.assertRaises(ValueError):
                    online_package.check_wizard(wizard, False)
            for name in ("BuzzRpcnService", "BuzzPackMap.exe"):
                binary = folder / name
                binary.touch()
                with self.assertRaises(ValueError):
                    online_package.check_native_tools(folder)
                binary.unlink()

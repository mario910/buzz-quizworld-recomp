"""Session commands on the private game pipes. Only public IDs go back to the UI."""
import ctypes as c
import json
import os
import re
import zipfile
import subprocess
import sys
import time

import rpcn


def keychain(value=None):
    """Same entry and JSON schema as BuzzSetup. None reads, empty bytes delete."""
    if sys.platform == "win32":
        class Credential(c.Structure):
            _fields_ = [("flags", c.c_uint), ("type", c.c_uint), ("target", c.c_wchar_p),
                        ("comment", c.c_void_p), ("time", c.c_uint64), ("size", c.c_uint),
                        ("data", c.c_void_p), ("persist", c.c_uint), ("count", c.c_uint),
                        ("attributes", c.c_void_p), ("alias", c.c_void_p), ("user", c.c_void_p)]
        api = c.windll.advapi32
        target = "BuzzSetup/RPCN"
        if value is None:
            ptr = c.POINTER(Credential)()
            if not api.CredReadW(target, 1, 0, c.byref(ptr)):
                return b""
            try:
                return c.string_at(ptr.contents.data, ptr.contents.size)
            finally:
                api.CredFree(ptr)
        if value:
            buf = c.create_string_buffer(value)
            item = Credential(type=1, target=target, size=len(value), data=c.addressof(buf), persist=2)
            return api.CredWriteW(c.byref(item), 0)
        return api.CredDeleteW(target, 1, 0)
    if sys.platform == "darwin":
        api = c.CDLL("/System/Library/Frameworks/Security.framework/Security")
        service, account = b"BuzzSetup/RPCN", b"RPCN"
        item, data, size = c.c_void_p(), c.c_void_p(), c.c_uint()
        args = (None, len(service), service, len(account), account)
        rc = api.SecKeychainFindGenericPassword(*args, c.byref(size), c.byref(data), c.byref(item))
        if rc:
            if value and rc == -25300:
                return api.SecKeychainAddGenericPassword(*args, len(value), value, None) == 0
            return False
        try:
            if value is None:
                return c.string_at(data, size.value)
            if value:
                return api.SecKeychainItemModifyAttributesAndData(item, None, len(value), value) == 0
            return api.SecKeychainItemDelete(item) == 0
        finally:
            api.SecKeychainItemFreeContent(None, data)
            api.CFRelease(item)
    args = ["store", "--label=BuzzSetup RPCN"] if value else ["lookup" if value is None else "clear"]
    env = os.environ.copy()
    env.pop("LD_LIBRARY_PATH", None)
    proc = subprocess.run(["/usr/bin/secret-tool", *args, "application", "BuzzSetup", "service", "RPCN"],
                          env=env, input=value or b"", capture_output=True, timeout=12)
    return proc.stdout.strip() if value is None else proc.returncode == 0


def store(value=None):
    try:
        if value is not None:
            return keychain(value)
        profile = json.loads(keychain() or b"{}")
        if isinstance(profile, dict) and all(isinstance(profile.get(k), str) for k in ("name", "password", "token")):
            rpcn.validate_name(profile["name"])
            return profile
    except (rpcn.ProtocolError, OSError, ValueError, subprocess.TimeoutExpired):
        pass
    return {}


class Panel:
    restart = False

    def attach(self, output, name, packs=()):
        self.packs = {}
        for pack in packs:
            try:
                self.packs[pack.language.lower() + str(pack.number)] = pack.identifier().hex
            except (OSError, ValueError, KeyError, RuntimeError, zipfile.BadZipFile):
                continue
        self.output = output
        self.name = name
        self.rows = None

    def send(self, *parts):
        data = b"BQS/" + b"\0".join(str(p).encode() for p in parts)
        self.output.write(rpcn.LENGTH.pack(len(data)) + data)

    def refresh(self, tls):
        rows = []
        for peer, kind, status in tls.friends.snapshot():
            data = tls.friends.activities.get(peer.encode(), b"")
            detail = ()
            if status == 1 and re.fullmatch(rb"BQ1/(menu|lobby|match)/[0-9]{1,4}/(-|[a-z0-9]{32})", data):
                _, activity, count, key = data.decode().split("/")
                matches = [slot for slot, value in self.packs.items() if value == key]
                detail = (activity, count, "-" if key == "-" else matches[0] if len(matches) == 1 else "?")
            rows.append((peer, kind, status, *detail))
        if rows != self.rows:
            self.send("begin")
            for row in rows:
                self.send("row", *row)
            self.send("end")
            self.rows = rows

    def disconnect(self, reason):
        self.name = ""
        self.rows = None
        self.send(reason)

    def command(self, packet, tls, sequence):
        op, *fields = packet.decode().split("\0")
        if tls:
            if op == "activity" and len(fields) == 2 and fields[0] in ("menu", "lobby", "match"):
                friends = tls.friends
                key = self.packs.get(fields[1].lower(), "0" * 32 if fields[1] else "-")
                comment = f"BQ1/{fields[0]}/{len(self.packs)}/{key}".encode()
                if friends.activity != comment:
                    friends.activity = comment
                    current, friends.last = friends.last or b"P", None
                    cmd, body = friends.request(self.name, current)
                    try:
                        rpcn.call(tls, cmd, sequence, body)
                    except rpcn.RequestDenied:
                        pass
                return tls
            if op == "logout":
                tls.close()
                self.disconnect("logout")
                return None
            if op in ("add", "remove", "cancel", "decline", "accept") and len(fields) == 1:
                try:
                    tls.friends.change(tls, sequence, self.name, op, fields[0])
                    self.send("done")
                except (rpcn.RequestDenied, rpcn.FriendInputError):
                    self.send("error")
            return tls
        if op == "profile":
            self.send("profile", store().get("name", ""))
            return
        if op == "forget":
            self.send("forgot" if store(b"") else "storage")
            return
        if op not in ("login", "create", "resend") or len(fields) != 5:
            self.send("error")
            return
        name, password, token, email, remember = fields
        saved = store() if op != "create" else {}
        same = saved.get("name") == name
        if same:
            password = password or saved["password"]
            token = token or saved["token"]
        sock = None
        try:
            rpcn.validate_account(name, password)
            if op == "create":
                rpcn.validate_email(email)
            sock = rpcn.connect()
            rpcn.hello(sock)
            if op == "create":
                rpcn.create_account(sock, name, password, email)
                self.send("created")
                return
            if op == "resend":
                rpcn.resend_token(sock, name, password)
                self.send("resent")
                return
            rpcn.login(sock, name, password, token)
            offset = rpcn.network_time(sock)
            ok = True
            if remember == "1":
                profile = dict(name=name, password=password, token=token)
                ok = saved == profile or store(json.dumps(profile).encode())
            elif same:
                ok = store(b"")
            self.name = name
            self.send("login", name, offset + time.monotonic_ns() // 1000)
            if not ok:
                self.send("storage")
            sock.friends.output = self.output
            for peer, state in sock.friends.roster.items():
                sock.friends.emit(peer, state)
            tls, sock = sock, None
            return tls
        except (rpcn.ProtocolError, OSError, EOFError, ValueError):
            self.send("error")
        finally:
            if sock:
                sock.close()

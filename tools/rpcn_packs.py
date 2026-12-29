"""Opt-in pack agreement between two named RPCN clients, in the game lobby."""

import hashlib
import os
import re
import secrets
import struct
import subprocess
import tempfile
import time
import uuid
import zipfile
from dataclasses import dataclass
from pathlib import Path

from questions import clu
from rpcn_rooms import rendezvous

ROW = struct.Struct(">H16s32s")
LIMIT = 16


class PackError(ValueError):
    pass


def canonical_script(data):
    # Relocation appends a LOADK constant per rewritten argument. Hash the
    # referenced values, including RK operands, independently of table indices.
    p = clu.load(data)
    if p.protos:
        raise PackError("Unexpected nested pack script")
    values = []

    def intern(i):
        if i >= len(p.consts):
            raise PackError('Invalid pack script constant index')
        v = p.consts[i]
        values.append(v)
        return len(values) - 1

    for i, op in enumerate(p.code):
        code = op & 63
        if code in (1, 5, 7):
            op = (op & 16383) | (intern(op >> 14) << 14)
        elif code in (6, 9, 23, 24, 25):
            for shift in (14,) if code == 6 else (14, 23):
                ref = (op >> shift) & 511
                if ref >= 256:
                    idx = intern(ref - 256)
                    if idx >= 256:
                        raise PackError("Too many operands")
                    op = (op & ~(255 << shift)) | (idx << shift)
        elif code not in (0, 2, 3, 22, 26, 27, 28, 30):
            raise PackError("Unknown pack opcode")
        p.code[i] = op
    p.consts = values
    return clu.dump(p)


def content_hash(path):
    result = hashlib.sha256()
    with zipfile.ZipFile(path) as archive:
        for item in sorted(archive.infolist(), key=lambda i: i.filename):
            result.update(item.filename.encode() + b"\0")
            digest = hashlib.sha256()
            if item.filename.endswith(".clu"):
                digest.update(canonical_script(small(archive, item.filename, 16 << 20)))
            else:
                with archive.open(item) as data:
                    digest = hashlib.file_digest(data, "sha256")
            result.update(digest.digest())
    return result.digest()


@dataclass(frozen=True)
class Pack:
    number: int
    language: str
    path: Path
    mapper: Path | None = None

    def identifier(self):
        with zipfile.ZipFile(self.path) as archive:
            # Legacy Studio builds have no persistent ID. Preserve identity
            # across edits to questions that leave title resources unchanged.
            if "PACK.UUID" in archive.namelist():
                try:
                    key = uuid.UUID(
                        small(archive, "PACK.UUID", 64).decode("ascii").strip()
                    )
                except ValueError as exc:
                    raise PackError(f"Invalid PACK.UUID in {self.path.name}.") from exc
            else:
                named = small(
                    archive, self.language + "/NAMEDTEXT/default.hst", 4194304
                )
                key = uuid.uuid5(
                    uuid.NAMESPACE_URL,
                    "urn:bqw:studio:"
                    + self.language
                    + ":"
                    + hashlib.sha256(named).hexdigest(),
                )
        return key

    def identity(self):
        key = self.identifier()
        if self.mapper and self.mapper.is_file():
            with tempfile.TemporaryDirectory(prefix="buzz-compare-") as scratch:
                target = Path(scratch) / "canonical.edat"
                rc = subprocess.run(
                    [
                        self.mapper,
                        self.path,
                        target,
                        self.language,
                        str(self.number),
                        "101",
                    ],
                    creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
                    timeout=45,
                    check=False,
                )
                if rc.returncode == 0:
                    return ROW.pack(self.number, key.bytes, content_hash(target))
        with self.path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").digest()
        return ROW.pack(self.number, key.bytes, digest)


def small(archive, key, limit):
    if archive.getinfo(key).file_size > limit:
        raise PackError("Invalid pack metadata.")
    return archive.read(key)


def inventory(game):
    base = game.parent / "runtime/dev_hdd0/game"
    result = []
    seen = set()
    conflicts = set()
    for path in sorted(base.glob("*/USRDIR/PACK*/*.[eE][dD][aA][tT]")):
        if path.parents[2].name not in {
            "BCES00647",
            "BCES00644",
            "BCES00645",
            "BCES00440",
            "BCUS98209",
            "BCES00646",
            "BCES00195",
            "BCES00098",
        }:
            continue
        m = re.fullmatch(r"([A-Z]{3})PACK(\d{4})\.edat", path.name, re.IGNORECASE)
        if not m or int(m[2]) <= 100 or path.parent.name.upper() != "PACK" + m[2]:
            continue
        lang = m[1].upper()
        slot = (lang, int(m[2]))
        if slot in seen:
            conflicts.add(slot)
        seen.add(slot)
        try:
            with zipfile.ZipFile(path) as archive:
                required = ("SCRIPTS/GENERATED/roundsetup.clu", "NAMEDTEXT/default.hst")
                if all(lang + "/" + key in archive.namelist() for key in required):
                    mapper = game.with_name(
                        "BuzzPackMap.exe" if os.name == "nt" else "BuzzPackMap"
                    )
                    result.append(
                        Pack(
                            int(m[2]), lang, path, mapper if mapper.is_file() else None
                        )
                    )
        except (OSError, zipfile.BadZipFile):
            continue
    return [p for p in result if (p.language, p.number) not in conflicts]


def offer(packs):
    if not 1 <= len(packs) <= LIMIT or len({p.number for p in packs}) != len(packs):
        raise PackError("Choose 1–16 installed packs with distinct numbers.")
    if len({p.language for p in packs}) != 1:
        raise PackError("Select packs in one game language.")
    try:
        return b"".join(sorted(p.identity() for p in packs))
    except (OSError, KeyError, zipfile.BadZipFile, RuntimeError) as exc:
        raise PackError("Cannot read the installed pack.") from exc


def parse(data):
    if not data or len(data) % ROW.size or len(data) > LIMIT * ROW.size:
        raise PackError("Invalid pack list")
    result = {slot: (key, digest) for slot, key, digest in ROW.iter_unpack(data)}
    if len(result) != len(data) // ROW.size or any(
        not 101 <= slot <= 9999 for slot in result
    ):
        raise PackError("Invalid pack numbers")
    return result


def decide(ours, theirs, local, remote):
    # Stable wire order across installations. Local numbers are never votes.
    if (local and local not in ours) or (remote and remote not in theirs):
        raise PackError("Unknown selection")
    shared = sorted(set(ours.values()) & set(theirs.values()))
    a, b = ours.get(local), theirs.get(remote)
    if a == b and shared:
        return "match", [a] if a else shared
    if not a and not b:
        return "none", shared
    # Both peers must report the same conflict, regardless of who is local.
    # A missing pack takes precedence over a different edition.
    version_conflict = False
    for chosen, inventory in ((a, theirs), (b, ours)):
        if chosen and chosen not in inventory.values():
            if any(k == chosen[0] for k, _ in inventory.values()):
                version_conflict = True
            else:
                return "missing", shared
    if version_conflict:
        return "version", shared
    return ("different" if a and b else "mode"), shared


def local_slots(inventory, shared):
    return [min(n for n, v in inventory.items() if v == key) for key in shared]


def negotiate(
    api, tls, name, peer, packs, selected, timeout=10, on_pair=None, choose=None
):
    rows = offer(packs)
    ours = parse(rows)
    hello = b"H" + packs[0].language.encode("ascii")
    nonce = secrets.token_bytes(16)
    with rendezvous(api, tls, name, peer, timeout) as room:
        room.send(hello + nonce)
        greeting = room.receive()
        if len(greeting) != 20 or greeting[:4] != hello:
            raise PackError("Incompatible game language")
        if on_pair:
            on_pair()
        remote = greeting[4:]
        room.send(b"O" + remote + struct.pack(">H", selected) + rows)
        theirs = room.receive()
        if not theirs.startswith(b"O" + nonce) or len(theirs) < 19:
            raise PackError("Unexpected offer")
        other = parse(theirs[19:])
        reason, plan = decide(
            ours, other, selected, int.from_bytes(theirs[17:19], "big")
        )
        if reason != "match":
            if not choose:
                raise PackError(reason)
            room.deadline = time.monotonic() + 80
            for turn in range(5):
                vote = choose(reason, local_slots(ours, plan), room)
                if not 0 <= vote <= len(plan):
                    raise PackError("Cancelled")
                room.send(b"V" + remote + bytes([turn, vote]))
                reply = room.receive()
                if (
                    len(reply) != 19
                    or reply[:18] != b"V" + nonce + bytes([turn])
                    or reply[-1] > len(plan)
                ):
                    raise PackError("Invalid vote")
                if reply[-1] == vote:
                    plan = [plan[vote - 1]] if vote else []
                    break
                reason = "again"
            else:
                raise PackError("No agreement")
        if plan and offer(packs) != rows:
            raise PackError("Local files changed")
        digest = hashlib.sha256(b"".join(k + d for k, d in plan)).digest()
        room.send(b"A" + remote + digest)
        if room.receive() != b"A" + nonce + digest:
            raise PackError("No confirmation")
    return ",".join(map(str, local_slots(ours, plan))) or "standard"

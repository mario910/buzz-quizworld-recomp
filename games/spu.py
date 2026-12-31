"""Inspect generated SPU inputs without loading or executing guest code."""
from hashlib import sha256
from pathlib import Path
import re

from launcher.profile_model import SpuProgram


def fingerprint(path):
    digest = sha256()
    with Path(path).open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def registrations(source):
    groups = {}
    pattern = re.compile(
        r'spu_workload_register_img\(\s*0x([\da-fA-F]{16})ULL,\s*(\w+)_spu_func_00000010,'
        r'\s*(\d+),\s*"(\w+)"\s*\);')
    for line in source.splitlines():
        if "spu_workload_register_img(" not in line or "extern " in line:
            continue
        match = pattern.fullmatch(line.strip())
        if not match or match[2] != match[4]:
            raise ValueError("Malformed SPU workload registration")
        image = int(match[3])
        name, values = groups.setdefault(image, (match[2], []))
        if name != match[2]:
            raise ValueError(f"Conflicting bindings for SPU image {image}")
        values.append(bytes.fromhex(match[1]))
    return tuple(SpuProgram(image, name, "registrations", sha256(b"".join(sorted(values))).hexdigest())
                 for image, (name, values) in sorted(groups.items()))


def inspect_spu(root, image_dir):
    programs = []
    for path in sorted((root / image_dir).glob("spu_*.elf")):
        match = re.fullmatch(r"spu_(\d{4})_at_[\da-fA-F]{8}", path.stem)
        if not match:
            raise ValueError(f"Unexpected SPU image name {path.name}")
        programs.append(SpuProgram(int(match[1]) + 1, path.stem, "elf", fingerprint(path)))
    jobs = root / "port/spu/jobmods_register.c"
    return tuple(programs) + registrations(jobs.read_text(encoding="utf-8"))

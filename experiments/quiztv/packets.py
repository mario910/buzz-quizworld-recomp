"""Extract straight-line PPU command builders from reviewed Quiz TV lifts."""
import hashlib
from pathlib import Path
import re
import sys

UNITS = {
    "001": ("b86f54cd2b4158dc", """
        36800 39AE8 39B70 39D20 3AF88 3B4C8 3B6B0 3BC48 3D310
        3E4E0 3EF00 3F7C8 40BD8"""),
    "002": ("dd081b969fc82708", """
        67C38 68F08 6CBF8 6D578 6EB58 70690 70FB8 7164C"""),
    "003": ("ae5df72c1452dbc6", "752A8 76020 834F0 85CF0"),
}
REG = re.compile(r"ctx->gpr\[(\d+)\]")
LINE = re.compile(r"    (?:ctx->gpr\[\d+\] = [^;{}]+|vm_write(?:32|64)\([^;{}]+\));")
CALL = re.compile(r"\b([a-zA-Z_]\w*)\(")
ALLOWED = {"vm_read8", "vm_read16", "vm_read32", "vm_read64",
           "vm_write32", "vm_write64", "ppc_rlw64", "ppc_rldicl", "ppc_rldicr"}


def eligible(line):
    return (LINE.fullmatch(line) and "ctx" not in REG.sub("", line)
            and set(CALL.findall(line)) <= ALLOWED)


def packet(block, name):
    used = sorted(set(REG.findall(block)), key=int)
    writes = sorted(set(re.findall(REG.pattern + " =", block)), key=int)
    load = "\n".join(f"    uint64_t r{i} = ctx->gpr[{i}];" for i in used)
    save = "\n".join(f"    ctx->gpr[{i}] = r{i};" for i in writes)
    body = REG.sub(r"r\1", block).replace("vm_write", "tv_store")
    if name == "tv_packet_00036800_16":
        def direct(match):
            bits, offset = match.groups()
            return f"__builtin_bswap{bits}(VM_RAW_LD(uint{bits}_t, r29 + {offset}))"
        fast = re.sub(r"vm_read(16|32)\(r29 \+ (0x[0-9A-F]+)\)", direct, body)
        fast = fast.replace("tv_store64(r30 + ", "tv_descriptor_store(r30 + ")
        if fast.count("tv_descriptor_store") != 21 or fast.count("VM_RAW_LD") != 28:
            raise ValueError("Review mesh source and destination spans")
        body = f"""    if (tv_descriptor_span(uint32_t(r29), uint32_t(r30))) {{
{fast}
    }} else {{
{body}
    }}"""
    return f"""static inline void {name}(ppu_context *ctx) {{
{load}
{body}
{save}
}}
"""


def extract(source, unit, extended=True):
    digest, targets = UNITS[unit]
    if hashlib.sha256(source.encode()).hexdigest()[:16] != digest:
        raise ValueError(f"review PPU unit {unit} before enabling packet extraction")
    selected = {int(pc, 16) for pc in targets.split()}
    if not extended:
        selected.discard(0x7164C)
    functions = re.split(r"(?=^void func_[0-9A-F]{8}\()", source, flags=re.M)
    blocks = {}
    for idx, fn in enumerate(functions):
        if not idx:
            continue
        render = int(fn[10:18], 16) in selected
        if not extended and not render:
            continue
        lines = fn.splitlines(keepends=True)
        out = []
        i = 0
        while i < len(lines):
            start = i
            while i < len(lines) and eligible(lines[i].rstrip()):
                i += 1
            if i == start:
                out.append(lines[i])
                i += 1
                continue
            block = "".join(lines[start:i]).rstrip()
            # Also group repeated stack spills. Never cross a call, label,
            # reservation, branch or access to non-GPR machine state.
            spills = block.count("vm_write64(ctx->gpr[1] + ")
            if extended:
                use = (render and block.count("vm_write") >= 2) or spills >= 4
            else:
                use = len(re.findall(r"vm_write(?:32|64)\(ctx->gpr\[(?!1\])", block)) >= 2
            if not use:
                out.append(block + "\n")
                continue
            name = f"tv_packet_{fn[10:18]}_{start}"
            blocks[name] = block
            out.append(f"""    if (tv_packets_enabled()) {{
        {name}(ctx);
        TV_PACKET_HIT({name});
    }} else {{
{block}
    }}
""")
        functions[idx] = "".join(out)
    if not blocks:
        raise ValueError("No matching PPU packets")
    functions.insert(1, '#include "packets.h"\n' +
                     "".join(packet(block, name) for name, block in blocks.items()))
    return "".join(functions), blocks


if __name__ == "__main__":
    src, dest, unit, *flags = sys.argv[1:]
    if flags and flags != ["--extended"]:
        raise ValueError("Expected --extended")
    result, blocks = extract(Path(src).read_text(), unit, bool(flags))
    print(f"Quiz TV PPU {unit}: {len(blocks)} regions,",
          sum(block.count("vm_write") for block in blocks.values()), "stores")
    if not Path(dest).exists() or Path(dest).read_text() != result:
        Path(dest).write_text(result)

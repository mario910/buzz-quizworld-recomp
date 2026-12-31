"""Exercise the auxiliary SPU kernels against generated reference loops."""
import random
import struct
from pathlib import Path
import subprocess
import sys
import tempfile


def samples(folder):
    rng = random.Random(3597)
    for count in (1, 2, 3, 5, 16, 63, 128):
        for job, pc in [(35, "0068"), (37, "3DF0"), (35, "0A98"),
                        (36, "0788"), (36, "0888")]:
            gpr = bytearray(rng.randbytes(128 * 16))
            ls = bytearray(rng.randbytes(256 * 1024))
            if pc in ("0068", "3DF0"):
                gpr[64:80] = bytes(16)
                regs = {3: 0x3000, 5: 0x3040, 6: 0x3040 + count*64}
            elif pc == "0A98":
                regs = {6: 0x4000, 7: 0x3008, 8: 0, 9: 65535, 81: 0x10000, 82: count}
                # Include a source crossing the end of local storage.
                struct.pack_into(">H", ls, 0x300c, 0x17ff)
                if count == 5:
                    regs[81] = 0x10010
                if count == 16:
                    regs[7] += 1  # unaligned fallback
            else:
                regs = {4: 0x6000, 12: 0x300c, 13: 0, 16: count, 20: 65535}
                struct.pack_into(">I", ls, 0x1320, regs[4])
                struct.pack_into(">I", ls, 0x1330, 0x8008 if count != 16 else 0x8004)
            for reg, value in regs.items():
                struct.pack_into("<I", gpr, reg*16, value)
            (folder / f"loop-{job}-0000{pc}-{count}.bin").write_bytes(gpr + ls)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as work:
        samples(Path(work))
        subprocess.run([sys.executable, "-B", Path(__file__).with_name("test_loops.py"),
                        sys.argv[1], work], check=True)

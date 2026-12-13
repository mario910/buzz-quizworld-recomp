"""Keep the exact reference lift; substitute reviewed completion/selector bodies only."""

from pathlib import Path as _Path
import sys as _sys
_sys.path.insert(0, str(_Path(__file__).resolve().parents[2]))
from pathlib import Path
import re
import hashlib
import json

ROOT = Path(__file__).resolve().parents[2]
PROFILES = (
    ("102", "015", "0026A8A0", "172c4c7ef2a5068e7a05c692d593b065c13f800e7f4bee3811582fc4a57e32b4",
     "0026BEEC", "98e80993997fb4424bb2755b3c8dd3cc4e7d39e4b9cf92dba4b0f57e34d474c1", "0026BF68", "0026BFB8"),
    ("100", "013", "00268108", "3ab70346a51189e6cb35b9959235a26175e33406c0013748859f693e5544862b",
     "002699F4", "c2109892a32d81f5d568829644ea4b6e23425b31e03fcca25938e3f1b9f7a032", "00269A74", "00269AC4"),
    ("us100", "014", "002689D0", "c5faad1b0203d0e1d3bcf898cb8c987c83236ee187cdffc6b4d1b0372d5d4425",
     "0026A2BC", "3088f25f37c4a6865be8b5f595bbd89374a597aa333b4dc9cdc5fe53afed6042", "0026A33C", "0026A38C"),
)


# Slot join (see port/native_join.h). The US 1.00 and 1.02 joins are the EU
# 1.00 function relinked: the same instructions with other addresses (1.02
# lacks one alignment nop). try_wait is the event-flag stub each executable's
# completion function (PROFILES entry) calls first.
JOIN_PROFILES = {
    "100": dict(join="00269C08", pin="cf2beed6811f7c54042c58852a13d281491e0ec1755b496c225630869a54dbd5",
                wait="00267EC0", lock="006A64D4", unlock="006A64F4", try_wait="006A4214", retire="00268028",
                wait_lr="00269C70", lock_lr="00269C80", retire_lr="00269C8C", unlock_lr="00269CA0"),
    "us100": dict(join="0026A4D0", pin="a6cef8029f1782cdf96e88754db0f92dd0e5422bbf5e728bb64ff241312e013f",
                  wait="00268788", lock="006A56E4", unlock="006A5704", try_wait="006A3444", retire="002688F0",
                  wait_lr="0026A538", lock_lr="0026A548", retire_lr="0026A554", unlock_lr="0026A568"),
    "102": dict(join="0026C030", pin="7974e004cbbf4542eeaeeb0a4973b5b73244f24151b80c4c6b3c4866de68cb09",
                wait="0026A66C", lock="0068F38C", unlock="0068F3AC", try_wait="0068CF6C", retire="0026A7C4",
                wait_lr="0026C094", lock_lr="0026C0A4", retire_lr="0026C0B0", unlock_lr="0026C0C4"),
}


def ordered_join(output, version):
    p = JOIN_PROFILES.get(version)
    if not p:
        print(f"Slot join: no reviewed {version} profile, original join kept")
        return output
    match = re.search(rf"(?ms)^void func_{p['join']}\(ppu_context\* ctx\) \{{.*?^\}}", output)
    if not match or hashlib.sha256(match.group().encode()).hexdigest() != p["pin"]:
        raise ValueError(f"Slot join differs from reviewed {version} profile")
    reference = match.group().replace(f"func_{p['join']}(", f"func_{p['join']}_reference(", 1)
    replacement = reference + '''
#include "../../port/native_join.h"
void func_{join}(ppu_context* ctx) {{
    static const int mode = [] {{ const char* e = getenv("BUZZ_JOIN_ORDERED");
        int value = e ? atoi(e) : 1;
        fprintf(stderr, "[join-ordered] mode=%d\\n", value); return value; }}();
    if (!mode) {{ func_{join}_reference(ctx); return; }}
    // Prologue, frame and saved registers exactly as the original.
    const uint64_t saved29 = ctx->gpr[29], saved31 = ctx->gpr[31];
    vm_write64(ctx->gpr[1] - 0x90, ctx->gpr[1]); ctx->gpr[1] -= 0x90;
    ctx->gpr[0] = ctx->lr;
    vm_write64(ctx->gpr[1] + 0xA0, ctx->gpr[0]);
    vm_write64(ctx->gpr[1] + 0x88, ctx->gpr[31]);
    vm_write64(ctx->gpr[1] + 0x78, ctx->gpr[29]);
    const uint32_t manager = (uint32_t)ctx->gpr[3];
    const uint32_t slot = (uint32_t)((((uint32_t)ctx->gpr[4]) << 11) + vm_read32(manager));
    const uint32_t mutex = manager + 0x100, flag = slot + 0x600;
    const int64_t seq = (int64_t)ctx->gpr[5];
    ctx->gpr[31] = slot;
    ctx->gpr[29] = mutex;
    if (vm_read8(slot + 0x790) != 0 && (int64_t)vm_read64(slot + 0x780) == seq) {{
        const bool peeked = buzz_join_wait_set(flag);
        if (!peeked) {{  // no non-consuming probe: original order
            ctx->gpr[3] = slot;
            ctx->lr = 0x{wait_lr}; func_{wait}(ctx); DRAIN_TRAMPOLINE(ctx);
        }}
        ctx->gpr[4] = 0;
        ctx->gpr[3] = mutex;
        ctx->lr = 0x{lock_lr}; func_{lock}(ctx); DRAIN_TRAMPOLINE(ctx);
        ctx->gpr[2] = vm_read64(ctx->gpr[1] + 0x28);
        bool retire = !peeked;
        bool joined = !peeked;
        if (peeked && vm_read8(slot + 0x790) != 0 && (int64_t)vm_read64(slot + 0x780) == seq) {{
            // Consume the completion inside the mutex the dependency setup uses.
            vm_write16(ctx->gpr[1] + 0x70, 1);
            ctx->gpr[3] = flag;
            ctx->gpr[4] = ctx->gpr[1] + 0x70;
            ctx->gpr[5] = 1;
            ctx->lr = 0x{lock_lr}; func_{try_wait}(ctx); DRAIN_TRAMPOLINE(ctx);
            ctx->gpr[2] = vm_read64(ctx->gpr[1] + 0x28);
            // Busy: a completion check under this mutex already consumed the
            // bit and retired the lap; only the in-flight bytes remain.
            retire = (uint32_t)ctx->gpr[3] == 0;
            joined = true;
        }}
        if (retire) {{
            ctx->gpr[3] = slot;
            ctx->lr = 0x{retire_lr}; func_{retire}(ctx); DRAIN_TRAMPOLINE(ctx);
        }}
        if (joined) {{
            vm_write8(slot + 0x791, 0);
            vm_write8(slot + 0x790, 0);
        }}
        ctx->gpr[0] = 0;
        ctx->gpr[3] = mutex;
        ctx->lr = 0x{unlock_lr}; func_{unlock}(ctx); DRAIN_TRAMPOLINE(ctx);
        ctx->gpr[2] = vm_read64(ctx->gpr[1] + 0x28);
    }}
    // Epilogue exactly as the original.
    ctx->gpr[0] = vm_read64(ctx->gpr[1] + 0xA0);
    ctx->gpr[29] = saved29;
    ctx->gpr[31] = saved31;
    ctx->lr = ctx->gpr[0];
    ctx->gpr[1] = ctx->gpr[1] + 0x90;
}}
'''.format(**p)
    print(f"Slot join: ordered {version} join at 0x{p['join']}")
    return output[:match.start()] + replacement + output[match.end():]


def generate(root=ROOT):
    candidates = []
    for profile in PROFILES:
        version, chunk, entry, pin, selector, selector_pin, wait, ready = profile
        path = root / f"port/recompiled/ppu_recomp_{chunk}.cpp"
        if not path.exists():
            continue
        original = path.read_text()
        match = re.search(rf"(?ms)^void func_{entry}\(ppu_context\* ctx\) \{{.*?^\}}", original)
        if match:
            if hashlib.sha256(match.group().encode()).hexdigest() != pin:
                raise ValueError(f"Completion body differs from reviewed {version} profile")
            candidates.append((profile, original, match, path.name))
    if len(candidates) != 1:
        raise ValueError("Expected exactly one reviewed completion profile")
    (version, chunk, entry, pin, selector, selector_pin, wait, ready), original, match, filename = candidates[0]
    reference = match.group().replace(f"func_{entry}(", "buzz_completion_reference(", 1)
    preamble = {"100": "#define BUZZ_COMPLETION_DISC100 1\n",
                "us100": "#define BUZZ_COMPLETION_US100 1\n"}.get(version, "")
    replacement = preamble + reference + '''
#include "../../port/native_completion.h"
#include "../../port/native_slot_queue.h"
extern "C" int ps3_spurs_try_busy_native(uint32_t);
void BUZZ_COMPLETION_FN(ppu_context* ctx) {
    static const int mode = [] { const char* e = getenv("BUZZ_NATIVE_COMPLETION");
        int value = e ? atoi(e) : 0;
        fprintf(stderr, "[native-completion] mode=%d\\n", value); return value; }();
    if (mode == 2 && buzz_native_completion_busy(ctx, ps3_spurs_try_busy_native)) return;
    if (mode) buzz_native_completion(ctx); else buzz_completion_reference(ctx);
}
'''
    output = original[:match.start()] + replacement + original[match.end():]
    selector_match = re.search(rf"(?ms)^void func_{selector}\(ppu_context\* ctx\) \{{.*?^\}}", output)
    if not selector_match or hashlib.sha256(selector_match.group().encode()).hexdigest() != selector_pin:
        raise ValueError(f"Slot selector differs from reviewed {version} profile")
    anchor = f"loc_{wait}:\n"
    if selector_match.group().count(anchor) != 1:
        raise ValueError("Ambiguous completion queue insertion")
    queued = selector_match.group().replace(anchor, anchor + f"        if (buzz_wait_completed_slot(ctx)) goto loc_{ready};\n")
    output = output[:selector_match.start()] + queued + output[selector_match.end():]
    output = ordered_join(output, version)
    dest = root / "analysis/native-completion"
    dest.mkdir(parents=True, exist_ok=True)
    (dest / filename).write_text(output)
    (dest / "reference.inc").write_text(reference)
    (dest / "profile.json").write_text(json.dumps(dict(version=version, source=filename)))
    print(f"Generated checked {version} completion/queue adapter: {dest / filename}")


if __name__ == "__main__":
    generate()

"""Bind the pinned 1.02 Image 41 allocator into a single host function."""
import re


def bind_update_ring(source, prefix):
    # Keep this bound to the source digest checked by generate-geometry-stagef.
    # The update rescheduled the allocator's scratch registers, branches and
    # spill state. Use its own register assignments at channel/report boundaries.
    blocks = {int(pc, 16): body for pc, body in re.findall(
        rf"(?ms)^void {prefix}([A-F0-9]{{4}})\(spu_context\* ctx\) \{{(.*?)^\}}", source)}
    first, tail, initial_report, shared_report = 0x3770, 0x3880, 0x3d68, 0x4008
    branch = re.compile(rf"\{{ ctx->pc = 0x([A-F0-9]+); g_spu_trampoline_fn = {prefix}([A-F0-9]{{4}}); return; \}}")
    pending = [first]
    emitted = {}
    while pending:
        pc = pending.pop()
        if pc in emitted:
            continue
        if not first <= pc < 0x4060:
            raise ValueError(f"Unexpected update ring block {pc:04X}")
        lines = []
        def jump(match):
            target = int(match[1], 16)
            if target != int(match[2], 16):
                raise ValueError(f"Mismatched update ring branch at {pc:04X}")
            if target in (initial_report, shared_report):
                # The first GETLLAR is lane-private. A report can hand that
                # reservation back to the lift before its PUTLLUC/replacement.
                register = "buzz_geometry_update_register_lane(ctx); " if target == initial_report else ""
                return "{ " + register + match[0][2:]
            pending.append(target)
            return f"goto ring_{target:04x};"

        for line in blocks[pc].splitlines():
            original = line.strip()
            if not original or original.startswith("/*"):
                continue
            line = branch.sub(jump, line)
            if pc == 0x38f0 and "g_spu_trampoline_fn = spu_indirect_branch" in line:
                # The preceding link and add return to the first atomic channel
                # operation after disabling interrupts.
                line = line.replace("g_spu_trampoline_fn = spu_indirect_branch; return;", "goto ring_38f8;")
                pending.append(0x38f8)
            if pc == 0x38f8 and "spu_wrch(ctx, MFC_Cmd, ctx->gpr[5]);" in line:
                line = "        buzz_geometry_update_reserve_lane(ctx, ctx->gpr[5]);"
            lines.append(line)
            if original == "SPU_RET(ctx);" or ("g_spu_trampoline_fn =" in original and not original.startswith("if ")):
                break
        emitted[pc] = f"ring_{pc:04x}:\n    ctx->pc = 0x{pc:04x};\n" + "\n".join(lines)

    native = "\n".join(emitted[pc] for pc in sorted(emitted))
    if tail not in emitted or native.count("buzz_geometry_update_reserve_lane(") != 1:
        raise ValueError("Incomplete 1.02 ring allocator binding")
    name = prefix + f"{first:04X}"
    signature = f"void {name}(spu_context* ctx) {{"
    if source.count(signature) != 1:
        raise ValueError("Missing 1.02 ring entry")
    wrapper = (f"static void {name}_reference(spu_context* ctx);\n"
               f"static void update_ring_native(spu_context* ctx) {{\n{native}\n}}\n"
               + signature + f"\n    buzz_geometry_update_ring(ctx, {name}_reference, update_ring_native);\n}}\n"
               + f"static void {name}_reference(spu_context* ctx) {{")
    return source.replace(signature, wrapper)

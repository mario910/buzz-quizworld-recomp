// Native ports of tools/codegen/generate-geometry-stagef.py (x86 desktop path),
// geometry_update_kernels.py, geometry_update_ring.py and the production
// output of generate-geometry-phase2.py.
#include "game_optimize.h"
#include "optimize_text.h"
#include <algorithm>
#include <map>

namespace prepare::opt {
namespace {
const QString prefix = "buzz_job_6eba_spu_func_0000";
const QString disc100A = "5ae9232d4f2d47004b687251b479b4515c1f2ea46e9f868332e3305a4a13434e";
const QString disc100B = "5368d1c2e3cdea0e6e3eb594e69cc7404b46980977aadbcbc3b5b9db6edff812";
const QString update102 = "7727abc0b151a75b9d480102192f2aac6b623da117d23e20662b8b7e02b3bd82";

QString block(const QString &name) {
    return "(?ms)^void " + name + R"(\(spu_context\* ctx\) \{(.*?)^\})";
}

QString bindUpdateKernels(QString source) {
    const std::vector<std::pair<int, std::vector<int>>> kernels{
        {0, {0x9008, 0x9158}}, {1, {0xB738, 0xB7EC, 0xB7F8}}, {3, {0x7990}}, {4, {0x4F88, 0x5048, 0x5140, 0x5158}},
        {5, {0xC968, 0xCA08}}, {8, {0x9670}}, {9, {0x4684, 0x46D8, 0x477C, 0x4790}}};
    int mask = 0;
    for (const auto &[kernel, blocks] : kernels)
        mask |= 1 << kernel;
    const auto support = QString("\n#include \"native_geometry_ls.h\"\n#define BUZZ_GEOMETRY_IMPLEMENTED_MASK %1\n").arg(mask) +
                         "extern unsigned buzz_geometry_active;\nextern int buzz_geometry_debug;\n"
                         "extern void buzz_geometry_run(spu_context*, void (*)(spu_context*), int (*)(spu_context*), unsigned);\n";
    source = replace(source, "#include \"spu_helpers.h\"", "#include \"spu_helpers.h\"\n" + support, 1);
    for (const auto &[kernel, blocks] : kernels) {
        for (int pc : blocks) {
            const auto name = prefix + hex(pc, 4);
            const auto match = search(block(name), source);
            require(match.has_value(), "Missing geometry block " + hex(pc, 4));
            const auto body = match->captured(1);
            bool clean = !search(R"(spu_(?:wrch|rdch|halt|stop|drain|rchcnt)|SPU_RET_REG)", body);
            for (const auto &field : findall(R"(ctx->(\w+))", body))
                clean = clean && (field == "pc" || field == "gpr");
            require(clean, "Unexpected side effect at " + hex(pc, 4));
            QStringList loads, stores;
            for (int n : registers(R"(ctx->gpr\[(\d+)\])", body))
                loads.append(QString("    u128 r%1 = ctx->gpr[%1];").arg(n));
            for (int n : registers(R"(ctx->gpr\[(\d+)\] =)", body))
                stores.append(QString("    ctx->gpr[%1] = r%1;").arg(n));
            auto optimized = sub(R"(ctx->gpr\[(\d+)\])", "r\\1", body);
            optimized = replace(optimized, "spu_ls_read128(ctx,", "buzz_geometry_ls_read(memory,");
            optimized = replace(optimized, "spu_ls_write128(ctx,", "buzz_geometry_ls_write(memory,");
            optimized = replace(replace(optimized, "return;", "goto done;"), "SPU_RET(ctx);", "goto ret;");
            const auto ret = optimized.contains("goto ret;") ? "ret:\n" + stores.join('\n') + "\n    SPU_RET(ctx);\n" : QString();
            const auto replacement =
                "static void " + name + "_original(spu_context* ctx) {" + body + "}\n" +
                "static void " + name + "_locals(spu_context* ctx) {\n    uint8_t* memory = ctx->ls;\n" + loads.join('\n') + "\n" +
                optimized + "\ndone:\n" + stores.join('\n') + "\n    return;\n" + ret + "}\n" +
                "static int " + name + "_native(spu_context* ctx) {\n"
                "    if (ctx->ls != ctx->ls_store || buzz_geometry_debug || g_spu_ls_probe > 0 ||\n"
                "        g_spu_ls_watch_n > 0 || g_spu_smc_watch > 0) return 0;\n    " + name + "_locals(ctx);\n    return 1;\n}\n" +
                "void " + name + "(spu_context* ctx) {\n" +
                QString("    if (!(buzz_geometry_active & %1)) { %2_original(ctx); return; }\n").arg(1 << kernel).arg(name) +
                QString("    buzz_geometry_run(ctx, %1_original, %1_native, %2);\n}").arg(name).arg(kernel);
            source = source.left(match->capturedStart()) + replacement + source.mid(match->capturedEnd());
        }
    }
    return source;
}

QString bindUpdateRing(const QString &source) {
    std::map<int, QString> blocks;
    for (const auto &match : finditer("(?ms)^void " + prefix + R"(([A-F0-9]{4})\(spu_context\* ctx\) \{(.*?)^\})", source))
        blocks.emplace(match.captured(1).toInt(nullptr, 16), match.captured(2));
    const int first = 0x3770, tail = 0x3880, initialReport = 0x3d68, sharedReport = 0x4008;
    const QString branch = R"(\{ ctx->pc = 0x([A-F0-9]+); g_spu_trampoline_fn = )" + prefix + R"(([A-F0-9]{4}); return; \})";
    std::vector<int> pending{first};
    std::map<int, QString> emitted;
    const auto lower = [](int pc) { return QString::number(pc, 16).rightJustified(4, '0'); };
    while (!pending.empty()) {
        const int pc = pending.back();
        pending.pop_back();
        if (emitted.count(pc))
            continue;
        require(first <= pc && pc < 0x4060 && blocks.count(pc), "Unexpected update ring block " + hex(pc, 4));
        QStringList lines;
        const auto jump = [&](const Match &match) {
            const int target = match.captured(1).toInt(nullptr, 16);
            require(target == match.captured(2).toInt(nullptr, 16), "Mismatched update ring branch at " + hex(pc, 4));
            if (target == initialReport || target == sharedReport) {
                const QString lane = target == initialReport ? "buzz_geometry_update_register_lane(ctx); " : "";
                return "{ " + lane + match.captured().mid(2);
            }
            pending.push_back(target);
            return "goto ring_" + lower(target) + ";";
        };
        for (auto line : blocks.at(pc).split('\n')) {
            const auto original = line.trimmed();
            if (original.isEmpty() || original.startsWith("/*"))
                continue;
            line = sub(branch, jump, line);
            if (pc == 0x38f0 && line.contains("g_spu_trampoline_fn = spu_indirect_branch")) {
                line = replace(line, "g_spu_trampoline_fn = spu_indirect_branch; return;", "goto ring_38f8;");
                pending.push_back(0x38f8);
            }
            if (pc == 0x38f8 && line.contains("spu_wrch(ctx, MFC_Cmd, ctx->gpr[5]);"))
                line = "        buzz_geometry_update_reserve_lane(ctx, ctx->gpr[5]);";
            lines.append(line);
            if (original == "SPU_RET(ctx);" || (original.contains("g_spu_trampoline_fn =") && !original.startsWith("if ")))
                break;
        }
        emitted[pc] = "ring_" + lower(pc) + ":\n    ctx->pc = 0x" + lower(pc) + ";\n" + lines.join('\n');
    }
    QStringList parts;
    for (const auto &[pc, text] : emitted)
        parts.append(text);
    const auto native = parts.join('\n');
    require(emitted.count(tail) && count(native, "buzz_geometry_update_reserve_lane(") == 1, "Incomplete 1.02 ring allocator binding");
    const auto name = prefix + hex(first, 4);
    const auto signature = "void " + name + "(spu_context* ctx) {";
    require(count(source, signature) == 1, "Missing 1.02 ring entry");
    const auto wrapper = "static void " + name + "_reference(spu_context* ctx);\n"
                         "static void update_ring_native(spu_context* ctx) {\n" + native + "\n}\n" + signature +
                         "\n    buzz_geometry_update_ring(ctx, " + name + "_reference, update_ring_native);\n}\n"
                         "static void " + name + "_reference(spu_context* ctx) {";
    return replace(source, signature, wrapper);
}

QString wrapStagefKernel(const QString &source, const QString &pc, const QString &native, int kernel, QString preamble) {
    const auto name = prefix + pc;
    const auto match = search("(?m)^void " + name + R"(\(spu_context\* ctx\) \{)", source);
    require(match.has_value(), "missing " + name);
    const auto end = index(source, "\n}", match->capturedEnd());
    const auto body = source.mid(match->capturedEnd(), end - match->capturedEnd());
    require(!search(R"(spu_(?:wrch|rdch|stop|mfc))", body), "0x" + pc + " has side effects beyond LS and registers");
    const auto wrapper = preamble + "void " + name + "(spu_context* ctx) {\n"
                         "    if (!buzz_stagef_mode) { " + name + "_reference(ctx); return; }\n" +
                         QString("    buzz_stagef_run(ctx, %1_reference, %2, %3);\n}\n").arg(name, native).arg(kernel);
    return source.left(match->capturedStart()) + "void " + name + "_reference(spu_context* ctx) {" + body + "\n}\n" + wrapper +
           source.mid(end + 2);
}

// generate-geometry-stagef.py localize_arm64_block: SPU registers stay in host
// locals within a block, including the fused 6EE0 back edge.
QString localizeArm64Block(const QString &text, const QString &pc) {
    const auto name = prefix + pc;
    const auto match = search(block(name), text);
    require(match.has_value(), "Missing ARM64 Stage F block " + pc);
    auto body = match->captured(1);
    const auto referenceBody = body;
    const bool fused = pc == "6EE8";
    QString prologue;
    if (fused) {
        const auto back = search(block(prefix + "6EE0"), text);
        require(back.has_value() && back->captured(1).contains("ctx->gpr[54] = spu_ori(ctx->gpr[39], 0);") &&
                    back->captured(1).contains("ctx->gpr[32] = spu_shlqbyi(ctx->gpr[35], 0);") &&
                    findall(R"(ctx->gpr)", back->captured(1)).size() == 4,
                "Geometry back edge 6EE0 changed; re-audit before fusing");
        const auto branch = "if (ctx->gpr[101]._u32[0] != 0) { ctx->pc = 0x6EE0; g_spu_trampoline_fn = " + prefix + "6EE0; return; }";
        require(count(body, branch) == 1, "Expected one geometry-loop back edge");
        prologue = "    unsigned fused_pairs = 0;\n"
                   "    const unsigned fusion_budget = buzz_spu_pure_loop_budget(ctx, 0x6EE0, 0x6EE8);\n";
        body = "\nloc_00006EE8:\n" + body;
        body = replace(body, branch,
                       "if (ctx->gpr[101]._u32[0] != 0 && fusion_budget && fused_pairs + 1 < fusion_budget) {\n"
                       "            ctx->gpr[54] = ctx->gpr[39]; ctx->gpr[32] = ctx->gpr[35];\n"
                       "            ++fused_pairs; goto loc_00006EE8;\n        }\n        " + branch);
    }
    bool clean = !search(R"(\b(?:spu_(?:wrch|rdch|stop|mfc|halt|drain|indirect)\w*|SPU_(?!RET\b)\w+)\()", body);
    for (const auto &field : findall(R"(ctx->(\w+))", body))
        clean = clean && (field == "gpr" || field == "pc");
    require(clean, "Unexpected side effect in ARM64 Stage F block " + pc);
    const auto used = registers(R"(ctx->gpr\[(\d+)\])", body);
    const auto written = registers(R"(ctx->gpr\[(\d+)\] =)", body);
    require(!written.count(0), "ARM64 Stage F block " + pc + " writes the return address");
    QStringList declarations, flushes;
    for (int reg : used)
        declarations.append(QString("    u128 r%1 = ctx->gpr[%1];").arg(reg));
    for (int reg : written)
        flushes.append(QString("ctx->gpr[%1] = r%1;").arg(reg));
    const auto flush = flushes.join(' ');
    auto local = sub(R"(ctx->gpr\[(\d+)\])", "r\\1", body);
    local = replace(local, "spu_ls_read128(ctx,", "buzz_geometry_ls_read(ls,");
    local = replace(local, "spu_ls_write128(ctx,", "buzz_geometry_ls_write(ls,");
    local = sub(R"(\b(return;|SPU_RET\(ctx\);))", [&](const Match &exit) { return flush + " " + exit.captured(); }, local);
    if (fused)
        local = replace(local, "return;", "buzz_spu_pure_loop_hops(ctx, 0x6EE0, 0x6EE8, fused_pairs); return;");
    const auto wrapper = "static void " + name + "_reference(spu_context* ctx) {" + referenceBody + "}\n"
                         "void " + name + "(spu_context* ctx) {\n"
                         "    if (buzz_stagef_mode != 1 || !buzz_stagef_arm_admit(ctx)) { " + name + "_reference(ctx); return; }\n"
                         "    uint8_t* ls = ctx->ls;\n" + prologue + declarations.join('\n') + "\n" + local + "}";
    return text.left(match->capturedStart()) + wrapper + text.mid(match->capturedEnd());
}
} // namespace

QString stagef(const Workspace &w, bool updateHost, bool arm64) {
    const auto dir = w.root + "/port/spu/buzz_job_6eba";
    const auto raw = liftBytes(dir + "/spu_recomp.c");
    const auto digest = sha256(raw);
    require(digest == disc100A || digest == disc100B || digest == update102,
            "Unreviewed geometry image; do not infer the native ABI from addresses");
    const bool disc100 = digest != update102;
    require(!arm64 || disc100 || updateHost, "ARM64 Stage F requires the reviewed disc lift or the 1.02 update host");
    auto source = QString::fromUtf8(raw);
    struct Kernel { QString pc, native; int id; };
    std::vector<Kernel> kernels = disc100
        ? std::vector<Kernel>{{"2C00", "buzz_stagef_native_normalize", 2}, {"63E0", "buzz_stagef_native_loop", 0}, {"C518", "buzz_stagef_native_xform", 1}}
        : std::vector<Kernel>{{"2C10", "buzz_stagef_native_normalize", 2}, {"6338", "buzz_stagef_native_loop", 0}, {"C3A0", "buzz_stagef_native_xform", 1}};
    if (arm64) // Only the reviewed NEON xform/normalize kernels on disc 1.00.
        kernels.erase(std::remove_if(kernels.begin(), kernels.end(), [&](const Kernel &k) { return !disc100 || (k.id != 1 && k.id != 2); }),
                      kernels.end());
    bool included = false;
    for (const auto &kernel : kernels) {
        QString preamble;
        if (!included) {
            if (disc100)
                preamble += "\n#define BUZZ_STAGEF_DISC100 1\n";
            preamble += QString("\n#include \"") + (arm64 ? "native_stagef_neon.h" : "native_stagef_loop.h") + "\"\n"
                        "extern void buzz_stagef_run(spu_context* ctx, void (*reference)(spu_context*),\n"
                        "                            int (*native)(spu_context*), int kernel);\n"
                        "extern int buzz_stagef_mode;\n";
            included = true;
        }
        source = wrapStagefKernel(source, kernel.pc, kernel.native, kernel.id, preamble);
    }
    if (arm64 && disc100) {
        source = replace(source, "#include \"native_stagef_neon.h\"", "#include \"native_stagef_neon.h\"\n#include \"spu_pure_loop.h\"", 1);
        for (const QString pc : {"6490", "6EE8"})
            source = localizeArm64Block(source, pc);
    }
    const QStringList probes = arm64 ? QStringList{} : disc100 ? QStringList{"6E08"} : QStringList{"6D28", "6888", "8FD4", "82B8"};
    for (const auto &pc : probes) {
        const auto probe = prefix + pc;
        const auto match = search("(?m)^void " + probe + R"(\(spu_context\* ctx\) \{)", source);
        require(match.has_value(), "missing " + probe);
        QString route;
        if (pc == "6D28" || pc == "6E08") {
            const auto [exitPc, baseReg, keptReg] = disc100 ? std::tuple{QString("6958"), 37, 50} : std::tuple{QString("6888"), 39, 51};
            route = QString("    if (buzz_stagef_mode) { buzz_stagef_cull_run(ctx, %1_body, buzz_stagef_native_cull, %2%3, %4, %5); return; }\n")
                        .arg(probe, prefix, exitPc).arg(baseReg).arg(keptReg);
        }
        source = source.left(match->capturedStart()) + "extern void buzz_stagef_probe(spu_context*, unsigned);\n"
                 "extern void buzz_stagef_cull_run(spu_context*, void (*)(spu_context*),\n"
                 "    int (*)(spu_context*), void (*)(spu_context*), unsigned, unsigned);\n"
                 "extern int buzz_stagef_probe_on;\n"
                 "static void " + probe + "_body(spu_context* ctx);\n"
                 "void " + probe + "(spu_context* ctx) {\n" +
                 (disc100 ? QString() : "    if (buzz_stagef_probe_on) buzz_stagef_probe(ctx, 0x" + pc + ");\n") + route +
                 "    " + probe + "_body(ctx);\n}\n"
                 "static void " + probe + "_body(spu_context* ctx) {" + source.mid(match->capturedEnd());
    }
    if (updateHost) {
        require(!disc100, "The update host adapter requires the pinned 1.02 lift");
        source = replace(source, "#include \"spu_recomp.h\"",
                         "#include \"spu_recomp.h\"\n#define BUZZ_GEOMETRY_UPDATE_HOST_ABI 1\n#include \"native_geometry_update.h\"");
        if (arm64) // The update's lifted fallbacks keep the SPU register ABI; RTZ stays checked.
            source = replace(source, "#include \"spu_helpers.h\"", "#include \"spu_helpers.h\"\n#include \"spu_neon_rtz.h\"\n"
                             "#define BUZZ_GEOMETRY_HOST_NEON 1\n#define BUZZ_GEOMETRY_LS_DRIVER 1", 1);
        source = bindUpdateKernels(source);
        source = bindUpdateRing(source);
        QStringList entries;
        for (const QString pc : {"AB18", "0C18", "02B0", "AD50", "6558", "2B90", "3770", "2DC0", "5460", "3598", "1308", "0660", "32C8", "27B0"})
            entries.append(prefix + pc);
        const auto table = "    static const buzz_geometry_job_functions update_functions = {" + entries.join(", ") + "};";
        const auto root = prefix + "1C30";
        auto signature = "void " + root + "(spu_context* ctx) {";
        require(count(source, signature) == 1, "Missing 1.02 geometry driver");
        source = replace(source, signature, "static void " + root + "_body(spu_context* ctx);\n" + signature + "\n" + table +
                                                "\n    buzz_geometry_update_run(ctx, " + root + "_body, &update_functions);\n}\n"
                                                "static void " + root + "_body(spu_context* ctx) {");
        QStringList commands;
        for (const QString pc : {"32C8", "04B0", "0030", "27B0"})
            commands.append(prefix + pc);
        for (const auto &[pc, encoder] : {std::pair<QString, QString>{"1308", "full"}, {"0660", "position"}}) {
            const auto fn = prefix + pc;
            signature = "void " + fn + "(spu_context* ctx) {";
            require(count(source, signature) == 1, "Missing 1.02 command encoder at " + pc);
            source = replace(source, signature, "static void " + fn + "_body(spu_context* ctx);\n" + signature +
                                                    "\n    static const buzz_geometry_command_functions commands = {" + commands.join(", ") + "};" +
                                                    "\n    buzz_geometry_job_emit_" + encoder + "(ctx, " + fn + "_body, &commands);\n}\n" +
                                                    "static void " + fn + "_body(spu_context* ctx) {");
        }
        const std::tuple<QString, QString, QString> calls[] = {
            {"2104", "AB18", ""}, {"2178", "02B0", ""}, {"2188", "AD50", ""},
            {"2194", "6558", "buzz_geometry_update_indices(ctx);"}, {"2258", "5460", "buzz_geometry_update_vertices(ctx);"}};
        for (const auto &[link, callee, native] : calls) {
            const auto call = "(?m)^        ctx->gpr\\[0\\] = spu_link\\(0x" + link + "\\); [^\\n]*" + prefix + callee + "\\(ctx\\);[^\\n]*$";
            int made = 0;
            source = sub(call, [&](const Match &match) {
                return "        if (!buzz_geometry_update_active(ctx)) { " + match.captured().trimmed() + " }" +
                       (native.isEmpty() ? QString() : " else { " + native + " }");
            }, source, 0, &made);
            require(made == 1, "Unexpected 1.02 geometry call at " + link);
        }
    }
    const auto out = w.root + (arm64 ? "/analysis/stagef-geometry-arm64" : "/analysis/stagef-geometry");
    writeText(out + "/spu_recomp.c", source);
    copyFile(dir + "/spu_recomp.h", out + "/spu_recomp.h");
    return out + "/spu_recomp.c";
}

namespace {
using Constants = std::vector<std::pair<int, std::vector<quint32>>>;
std::vector<quint32> all4(quint32 v) { return {v, v, v, v}; }
const Constants unit24{{45, all4(0x00010203)}, {85, {0, 0x3f800000, 0x3f800000, 0}}, {86, {0xf0, 0x3ff, 0x3ff, 0}},
                       {87, {0xfffffffc, 0xfffffffa, 0xfffffffc, 0}}, {88, {0x7fffffff, 0x7fffffff, 0x7fffffff, 0}},
                       {89, {0, 0, 0, 0x0c0d0e0f}}, {96, {0x08080808, 0x08080808, 0x08080808, 0}},
                       {97, {0x80000000, 0x80000000, 0x80000000, 0xffffffff}}, {101, all4(0xc6353150)}, {102, all4(0x46352e7c)},
                       {108, all4(0x03030303)}, {109, {0x04050607, 0x08090a0b, 0x14151617, 0x18191a1b}}, {110, all4(0x3f800000)},
                       {112, {0x00010203, 0x04050607, 0x08090a0b, 0x0c0d0e0f}}};
const Constants skin{{38, all4(0x00010203)}, {39, {0x08090a0b, 0x00010203, 0x04050607, 0x0c0d0e0f}},
                     {43, {0x04050607, 0x08090a0b, 0x00010203, 0x0c0d0e0f}}, {51, {0xffffffff, 0xffffffff, 0xffffffff, 0}},
                     {55, all4(0x3f800000)}, {77, {0x1c1d1e1f, 0x04050607, 0x08090a0b, 0x80808080}},
                     {81, {0x80808080, 0x0c0d0e0f, 0x1c1d1e1f, 0x80808080}}, {87, all4(0x0c0d0e0f)}, {88, all4(0x08090a0b)},
                     {89, all4(0x04050607)}, {90, all4(0x3b808080)}, {94, {0x80808008, 0x8080800a, 0x8080800c, 0x8080800e}},
                     {95, {0x80808000, 0x80808002, 0x80808004, 0x80808006}}};
const Constants half{{33, {0x00010405, 0x08090c0d, 0x10111415, 0x18191c1d}}, {37, all4(0x80008000)}, {38, all4(0x38000000)},
                     {56, all4(0x47804780)}, {57, all4(0x38003800)}, {58, all4(0x7bff7bff)}};
const Constants dehalf{{2, all4(0x00010203)}, {15, all4(0x70000000)}, {16, all4(0x38000000)},
                       {21, {0x00010203, 0x04050607, 0x08090a0b, 0x0c0d0e0f}}, {22, all4(0x03030303)},
                       {23, {0x00018080, 0x02038080, 0x04058080, 0x06078080}}, {45, all4(0x80000000)}};
const Constants pointers{{14, {0, 15, 0, 15}}, {16, {0, 0x7fff, 0, 0}}, {17, {0x04050607, 0x80808080, 0x0c0d0e0f, 0x80808080}}};
const Constants float3{{15, {0x0c0d0e0f, 0x10111213, 0x14151617, 0x18191a1b}}, {17, {0x08090a0b, 0x0c0d0e0f, 0x10111213, 0x14151617}},
                       {18, {0x04050607, 0x08090a0b, 0x0c0d0e0f, 0x10111213}}, {21, all4(0x3f800000)}, {22, {0, 0, 0, 0xffffffff}}};
const Constants emitWords{{45, all4(0xfff0)}, {47, all4(0x00010203)}, {48, all4(12)}, {49, {0x10111213, 0x14151617, 0x18191a1b, 0x1c1d1e1f}},
                     {54, {0, 4, 8, 12}}, {63, {0x00010203, 0x04050607, 0x08090a0b, 0x0c0d0e0f}}};
const Constants triangles{{36, all4(0xf000)}, {37, all4(0xf00)}, {38, all4(0xaaaa)},
                          {83, {0x00010203, 0x04050607, 0x08090a0b, 0x0c0d0e0f}}, {85, all4(0x03030303)}};
const Constants compact{{36, {0xfffffffb, 0xfffffffe, 0, 0}}, {46, {0x0d04051c, 0x1d14150c, 0x0d04051c, 0x1d14150c}},
                        {50, all4(0x3ff800)}, {51, {0x08090001, 0x18191011, 0x08090001, 0x18191011}}, {45, all4(0xf000)},
                        {48, all4(4)}, {49, {0x10111213, 0x14151617, 0x18191a1b, 0x1c1d1e1f}}, {54, {0, 4, 8, 12}},
                        {62, all4(0x00010203)}, {63, {0x00010203, 0x04050607, 0x08090a0b, 0x0c0d0e0f}}};

QString constantDeclarations(const Constants &values) {
    QStringList lines;
    for (const auto &[r, words] : values) {
        QStringList assigns;
        for (size_t i = 0; i < words.size(); ++i)
            assigns.append(QString("constant%1._u32[%2] = 0x%3u;").arg(r).arg(i).arg(words[i], 0, 16));
        lines.append(QString("    u128 constant%1; ").arg(r) + assigns.join(' '));
    }
    return lines.join('\n');
}

QString constantsGuard(const QString &name, const Constants &values) {
    QString guard = "static int buzz_" + name + "_constants_match(const spu_context* ctx) {\n" + constantDeclarations(values) + "\n";
    guard += "#if defined(__aarch64__)\n    uint32x4_t mismatch = vdupq_n_u32(0);\n";
    QStringList neon, sse;
    for (const auto &[r, words] : values) {
        neon.append(QString("    mismatch = vorrq_u32(mismatch, veorq_u32(vld1q_u32(ctx->gpr[%1]._u32), vld1q_u32(constant%1._u32)));").arg(r));
        sse.append(QString("    mismatch = _mm_or_si128(mismatch, _mm_xor_si128(_mm_loadu_si128((const __m128i*)&ctx->gpr[%1]), "
                           "_mm_loadu_si128((const __m128i*)&constant%1)));").arg(r));
    }
    guard += neon.join('\n') + "\n    return vmaxvq_u32(mismatch) == 0;\n#else\n    __m128i mismatch = _mm_setzero_si128();\n";
    guard += sse.join('\n');
    return guard + "\n    return _mm_testz_si128(mismatch, mismatch);\n#endif\n}\n";
}

QString replaceFunction(const QString &source, const QString &name, const QString &replacement) {
    int made = 0;
    auto result = sub("(?ms)^void " + name + R"(\(spu_context\* ctx\) \{.*?^\})", [&](const Match &) { return replacement; }, source, 1, &made);
    require(made == 1, "Missing reviewed geometry function " + name);
    return result;
}
} // namespace

QString geometryPhase2(const Workspace &w, bool arm64) {
    const auto raw = liftBytes(w.root + "/port/spu/buzz_job_6eba/spu_recomp.c");
    require(sha256(raw) == disc100B, "Unreviewed phase-2 lift; audit before adding a pin");
    const auto parent = stagef(w, false, arm64);
    auto source = readText(parent);
    if (source.startsWith("/* Auto-generated by BuzzPrepare"))
        source = QString::fromUtf8(liftBytes(parent));
    QString support = "#include \"native_geometry_shuffle.h\"\n#include \"native_geometry_ls.h\"";
    support += "\nextern void buzz_geometry_run(spu_context*, void (*)(spu_context*), int (*)(spu_context*), unsigned);\n";
    support += "extern int buzz_geometry_debug;\nextern unsigned buzz_geometry_active;\n";
    struct Kernel { int bit; QString pc, header; const Constants *constants; };
    const Kernel kernels[] = {{0, "9148", "unit24", &unit24}, {1, "B880", "skin", &skin}, {2, "4AB0", "half", &half},
                              {5, "CAD8", "half_decode", &dehalf}, {10, "0988", "pointers", &pointers}, {12, "28F0", "fill", nullptr},
                              {8, "97A8", "float3", &float3}, {9, "46FC", "emit", &emitWords}, {3, "7A90", "triangles", &triangles},
                              {6, "78A8", "indices", nullptr}, {4, "5008", "compact", &compact}};
    int mask = 0;
    for (const auto &kernel : kernels)
        mask |= 1 << kernel.bit;
    support += QString("#define BUZZ_GEOMETRY_IMPLEMENTED_MASK %1\n").arg(mask);
    if (arm64)
        support += "#include \"spu_neon_rtz.h\"\n";
    for (const auto &kernel : kernels) {
        if (kernel.constants)
            support += constantsGuard(kernel.header == "half_decode" ? QString("dehalf") : kernel.header, *kernel.constants);
        support += "#include \"native_geometry_" + kernel.header + ".h\"\n";
    }
    source = replace(source, "#include \"spu_helpers.h\"", "#include \"spu_helpers.h\"\n" + support, 1);
    std::map<QString, QString> bodies;
    for (const QString pc : {"9148", "92A0", "B880", "B934", "B940", "4AB0", "CAD8", "CB78", "0988", "09E0", "28F0", "97A8", "46FC",
                             "4750", "4808", "47F0", "7A90", "78A8", "5008", "51E0", "50C8", "51C8"}) {
        const auto match = search(block(prefix + pc), source);
        require(match.has_value(), "Missing reviewed block " + pc);
        const auto body = match->captured(1);
        bool clean = !search(R"(spu_(?:wrch|rdch|stop|drain|halt))", body);
        for (const auto &field : findall(R"(ctx->(\w+))", body))
            clean = clean && (field == "gpr" || field == "pc");
        require(clean, "Unreviewed side effect in " + pc);
        bodies[pc] = body;
    }
    const auto f = [](const QString &pc) { return prefix + pc; };
    const auto noinline = QString("static __attribute__((noinline)) ");
    const auto run = [&](const QString &name, int bit, const QString &inactive) {
        return QString("void %1(spu_context* ctx) { if (!(buzz_geometry_active & %2)) { %1_%3(ctx); return; } "
                       "buzz_geometry_run(ctx, %1_reference, %1_native, %4); }").arg(name).arg(1 << bit).arg(inactive).arg(bit);
    };
    const auto native = [&](const QString &name, const QString &helper, const QString &args) {
        return noinline + "int " + name + "_native(spu_context* ctx) { return " + helper + "(ctx, " + args + "); }\n";
    };
    const auto setup = [&](const QString &pc) { return "static void " + f(pc) + "_setup(spu_context* ctx) {" + bodies[pc] + "}\n"; };
    const auto reference = [&](const QString &pc) { return noinline + "void " + f(pc) + "_reference(spu_context* ctx) {" + bodies[pc] + "}\n"; };
    // Setup/tail kernels whose reference loops over the original continuation.
    auto name = f("9148");
    source = replaceFunction(source, name, setup("9148") +
        noinline + "void " + name + "_reference(spu_context* ctx) { do { " + name + "_setup(ctx); " + f("92A0") + "(ctx); } while (ctx->pc == 0x9148); }\n" +
        native(name, "buzz_unit24_native", name + "_setup, " + f("92A0")) + run(name, 0, "setup"));
    name = f("B880");
    source = replaceFunction(source, name, setup("B880") +
        noinline + "void " + name + "_reference(spu_context* ctx) { " + name + "_setup(ctx); " + f("B940") + "(ctx); while (ctx->pc == 0xB934) { " +
        f("B934") + "(ctx); " + f("B940") + "(ctx); } }\n" + native(name, "buzz_skin_native", name + "_setup, " + f("B940")) + run(name, 1, "setup"));
    name = f("4AB0");
    source = replaceFunction(source, name, reference("4AB0") + native(name, "buzz_half_native", name + "_reference") + run(name, 2, "reference"));
    name = f("CAD8");
    source = replaceFunction(source, name, setup("CAD8") +
        noinline + "void " + name + "_reference(spu_context* ctx) { do { g_spu_trampoline_fn = 0; " + name + "_setup(ctx); g_spu_trampoline_fn = 0; " +
        f("CB78") + "(ctx); } while (ctx->pc == 0xCAD8); }\n" + native(name, "buzz_dehalf_native", name + "_reference") + run(name, 5, "setup"));
    name = f("0988");
    source = replaceFunction(source, name, setup("0988") +
        noinline + "void " + name + "_reference(spu_context* ctx) { do { g_spu_trampoline_fn = 0; " + name + "_setup(ctx); g_spu_trampoline_fn = 0; " +
        f("09E0") + "(ctx); } while (ctx->pc == 0x988); }\n" + native(name, "buzz_pointers_native", name + "_reference") + run(name, 10, "setup"));
    name = f("28F0");
    source = replaceFunction(source, name, reference("28F0") + native(name, "buzz_fill_native", name + "_reference") + run(name, 12, "reference"));
    name = f("97A8");
    source = replaceFunction(source, name, reference("97A8") + native(name, "buzz_float3_native", name + "_reference") + run(name, 8, "reference"));
    name = f("46FC");
    source = replaceFunction(source, name, setup("46FC") +
        noinline + "void " + name + "_reference(spu_context* ctx) { do { g_spu_trampoline_fn = 0; " + name + "_setup(ctx); g_spu_trampoline_fn = 0; "
        "if (ctx->pc == 0x4750) " + f("4750") + "(ctx); else " + f("4808") + "(ctx); g_spu_trampoline_fn = 0; " + f("47F0") +
        "(ctx); } while (ctx->pc == 0x46FC); }\n" + native(name, "buzz_emit_native", name + "_reference") + run(name, 9, "setup"));
    name = f("7A90");
    source = replaceFunction(source, name, reference("7A90") + native(name, "buzz_triangles_native", name + "_reference") + run(name, 3, "reference"));
    name = f("78A8");
    source = replaceFunction(source, name, reference("78A8") + native(name, "buzz_index_native", name + "_reference") + run(name, 6, "reference"));
    name = f("5008");
    source = replaceFunction(source, name, setup("5008") +
        noinline + "void " + name + "_reference(spu_context* ctx) { do { g_spu_trampoline_fn = 0; " + name + "_setup(ctx); g_spu_trampoline_fn = 0; "
        "if (ctx->pc == 0x51E0) " + f("51E0") + "(ctx); else " + f("50C8") + "(ctx); g_spu_trampoline_fn = 0; " + f("51C8") +
        "(ctx); } while (ctx->pc == 0x5008); }\n" + native(name, "buzz_compact_native", name + "_reference") + run(name, 4, "setup"));
    const auto out = w.root + (arm64 ? "/analysis/native-geometry/arm64" : "/analysis/native-geometry/phase2");
    writeText(out + "/spu_recomp.c", source);
    copyFile(w.root + "/port/spu/buzz_job_6eba/spu_recomp.h", out + "/spu_recomp.h");
    return out + "/spu_recomp.c";
}
} // namespace prepare::opt

// Native port of tools/codegen/generate-audio-compressor.py: localize SPU
// registers in hash-pinned compressor, mixer and ATRAC DSP blocks.
#include "game_optimize.h"
#include "optimize_text.h"
#include <map>

namespace prepare::opt {
namespace {
using Tails = std::map<QString, QStringList>;
using Relocate = std::function<QString(const QString &)>;
const QString reg = R"(ctx->gpr\[(\d+)\])";

const QStringList mixerSimdOrder{"00004A4C", "000047B4", "0000AC1C", "00008400", "00005524", "000053DC", "0000A290",
                                 "0000A214", "0000A504", "0000C65C", "000059C0", "00008578", "000055DC", "000057EC"};
const Tails mixerSimd{{"00004A4C", {}}, {"000047B4", {"00004890"}}, {"0000AC1C", {"0000ACA4"}}, {"00008400", {"00008460"}},
                      {"00005524", {"000055B8"}}, {"000053DC", {"00004DA8"}}, {"0000A290", {"0000A338"}},
                      {"0000A214", {"0000A27C"}}, {"0000A504", {"0000A590"}}, {"0000C65C", {"0000C6C0"}},
                      {"000059C0", {"00005BA4"}}, {"00008578", {"0000899C"}}, {"000055DC", {}}, {"000057EC", {"00005890"}}};
struct Copy { int count, src, dst; QString exit, finish; };
const std::map<QString, Copy> atracCopies{
    {"00037AE8", {13, 4, 7, "00037BE0", "00037B0C"}}, {"00036EB0", {5, 7, 8, "000377A8", "00036ED8"}},
    {"00037750", {5, 7, 8, "00036F40", "00037778"}}, {"00037148", {15, 7, 8, "00037408", "00037170"}},
    {"00037590", {5, 4, 7, "00037078", "000375BC"}}};
const QStringList atracSimdOrder{"00034770", "00034840", "000344E0", "000363E0", "00034B58", "00034930", "00034608", "000342E8",
                                 "00035600", "000358B0", "00033DE8", "00034410", "000352D8", "000341E0", "00035030", "00034F38",
                                 "00037AE8", "00036EB0", "00037750", "00037148", "00037590", "000368B8", "00036370", "0003614C"};
const Tails atracSimd{
    {"00034770", {"00034840"}}, {"00034840", {"000348C4"}}, {"000344E0", {"00034400", "00034608"}}, {"000363E0", {"00036538"}},
    {"00034B58", {"00035294", "00034ED8"}}, {"00034930", {"00034B58"}}, {"00034608", {"00034770"}}, {"000342E8", {"00034400"}},
    {"00035600", {"00035460", "000357E8"}}, {"000358B0", {"0003405C"}}, {"00033DE8", {"0003405C"}}, {"00034410", {"000344E0"}},
    {"000352D8", {"000342D8"}}, {"000341E0", {"000342D8"}}, {"00035030", {"00034ED8", "00035294"}}, {"00034F38", {"00035028"}},
    {"00037AE8", {"00037BE0", "00037B0C"}}, {"00036EB0", {"000377A8", "00036ED8"}}, {"00037750", {"00036F40", "00037778"}},
    {"00037148", {"00037408", "00037170"}}, {"00037590", {"00037078", "000375BC"}},
    {"000368B8", {"00036890", "00036950"}}, {"00036370", {"000363E0"}}, {"0003614C", {"000360F8", "000353C8"}}};
const std::map<QString, std::vector<std::pair<int, int>>> loopShuffles{
    {"000055DC", {{15, 4}, {16, 4}}}, {"000057EC", {{18, 4}, {19, 4}}}, {"00036370", {{36, 4}}}, {"000368B8", {{16, 4}}}};

QString optimizeSampleLoop(const QString &entry, QString body, const QString &actualEntry) {
    if (atracCopies.count(entry)) {
        const auto &c = atracCopies.at(entry);
        const auto finish = "goto loc_" + actualEntry + ";";
        require(count(body, finish) == 1, "Unexpected ATRAC copy loop");
        const auto begin = QString("    if (audio_copy_quads(ctx, &r%1, &r%2, &r%3, &r2, &r3)) goto copy_finished;\n").arg(c.count).arg(c.src).arg(c.dst);
        return begin + replace(body, finish, finish + "\ncopy_finished:");
    }
    if (entry == "0003614C") {
        const QString select = "r5 = spu_cwx(r4, r7);";
        const QString insert = "spu_shufb(r11, r3, r5)";
        require(count(body, select) == 1 && count(body, insert) == 1, "Unexpected ATRAC sample insertion");
        const QString setup = "    r5 = spu_cwx(spu_a(r12, r6), r7);\n"
                              "    const __m128i mask = audio_sample_mask(r12._u32[0] + r6._u32[0] + r7._u32[0]);\n";
        return setup + replace(replace(body, select, ""), insert, "audio_insert_sample(r11, r3, mask)");
    }
    QString setup;
    for (const auto &[r, expected] : loopShuffles.at(entry)) {
        int hits = 0;
        body = sub(QString(R"(spu_shufb\((r\d+), (r\d+), r%1\))").arg(r), QString("audio_shuffle_samples(\\1, \\2, mask%1)").arg(r), body, 0, &hits);
        require(hits == expected, "Unexpected sample shuffle schedule");
        setup += QString("    const audio_shuffle_mask mask%1 = audio_prepare_shuffle(r%1);\n").arg(r);
    }
    if (entry == "000368B8") {
        int hits = 0;
        body = sub(R"(spu_cflts\((r\d+), 157\))", "audio_pcm_fixed16(\\1)", body, 0, &hits);
        require(hits == 8, "Unexpected PCM conversion schedule");
    }
    return setup + body;
}

bool word(const QString &text, const QString &name) {
    return search("\\b" + QRegularExpression::escape(name) + "\\b", text).has_value();
}

bool assigned(const QString &text, const QString &name) {
    return search("\\b" + QRegularExpression::escape(name) + " =", text).has_value();
}

QString pairIndependentQuads(QString local, bool pairFma) {
    std::vector<std::pair<QString, QString>> operations{{"fs", "audio_difference8"}, {"fa", "audio_sum8"}, {"fm", "audio_product8"}};
    if (pairFma)
        operations.push_back({"fma", "audio_fma8"});
    for (const auto &[op, helper] : operations) {
        QStringList operands;
        for (int i = 0; i < (op == "fma" ? 3 : 2); ++i)
            operands.append(R"((r\d+))");
        const auto pattern = "        (r\\d+) = spu_" + op + "\\(" + operands.join(", ") + "\\);";
        for (bool changed = true; changed;) {
            changed = false;
            const auto sites = finditer(pattern, local);
            for (qsizetype i = 0; i + 1 < sites.size(); ++i) {
                const auto &a = sites[i];
                const auto &b = sites[i + 1];
                const auto gap = local.mid(a.capturedEnd(), b.capturedStart() - a.capturedEnd());
                const auto aGroups = a.capturedTexts().mid(1);
                const auto bGroups = b.capturedTexts().mid(1);
                bool coupled = gap.contains("goto ") || gap.contains("return;") || gap.contains("loc_") || gap.contains("audio_") ||
                               bGroups.contains(a.captured(1)) || word(gap, a.captured(1));
                for (qsizetype j = 1; j < aGroups.size() && !coupled; ++j)
                    coupled = assigned(gap, aGroups[j]);
                if (coupled)
                    continue;
                const auto args = (aGroups.mid(1) + bGroups.mid(1) + QStringList{"&" + a.captured(1), "&" + b.captured(1)}).join(", ");
                local = local.left(a.capturedStart()) + lstrip(gap, "\n") + "        " + helper + "(" + args + ");" + local.mid(b.capturedEnd());
                changed = true;
                break;
            }
        }
    }
    require(local.contains("audio_"), "Expected independent audio quads");
    return local;
}

QString fuseSignedBytes(QString body, int expected) {
    int fused = 0;
    auto matches = finditer(R"(        (r\d+) = spu_xsbh\((r\d+)\);\n)", body);
    for (auto it = matches.rbegin(); it != matches.rend(); ++it) {
        const auto dest = it->captured(1);
        const auto target = "        " + dest + " = spu_xshw(" + dest + ");";
        const auto end = body.indexOf(target, it->capturedEnd());
        if (end < 0)
            continue;
        const auto gap = body.mid(it->capturedEnd(), end - it->capturedEnd());
        if (search("\\b" + dest + "\\b|\\bgoto\\b|\\breturn\\b|\\bloc_", gap))
            continue;
        body = body.left(it->capturedStart()) + "        " + dest + " = audio_signed_bytes(" + it->captured(2) + ");\n" + gap +
               body.mid(end + target.size());
        ++fused;
    }
    require(fused == expected, QString("Unexpected signed-byte schedule: %1 of %2").arg(fused).arg(expected));
    return body;
}

QString mixerSimdBody(const QString &entry, QString body) {
    if (entry == "00004A4C") {
        const std::pair<int, QString> unpacks[] = {{33, "unpacklo_epi32"}, {31, "unpackhi_epi32"}, {29, "unpacklo_epi64"}, {28, "unpackhi_epi64"}};
        for (const auto &[selector, unpack] : unpacks) {
            int hits = 0;
            body = sub(QString(R"(spu_shufb\((r\d+), (r\d+), r%1\))").arg(selector),
                       "rtz_store(_mm_" + unpack + "(rtz_load(\\1), rtz_load(\\2)))", body, 0, &hits);
            require(hits == 8, "Unexpected audio transpose schedule");
        }
        return body;
    }
    if (entry == "000053DC" || entry == "000059C0" || entry == "00008578" || entry == "0000C65C")
        return pairIndependentQuads(body, entry == "00008578");
    const std::map<QString, std::pair<QString, QString>> operations{
        {"000047B4", {"fm", "audio_product8"}}, {"00005524", {"fm", "audio_product8"}}, {"0000A504", {"fma", "audio_mix8"}},
        {"0000A290", {"fma", "audio_mix8"}}, {"0000A214", {"fm", "audio_product8"}}, {"0000AC1C", {"fma", "audio_mix8"}},
        {"00008400", {"csflt", "audio_pcm8"}}};
    const auto &[operation, helper] = operations.at(entry);
    const auto ops = finditer("        (r\\d+) = spu_" + operation + "\\(([^)]+)\\);", body);
    require(ops.size() == 8, "Expected eight sample quads");
    for (int pair = 3; pair >= 0; --pair) {
        const auto &a = ops[pair * 2];
        const auto &b = ops[pair * 2 + 1];
        auto left = a.captured(2).split(", ");
        auto right = b.captured(2).split(", ");
        const auto between = body.mid(a.capturedEnd(), b.capturedStart() - a.capturedEnd());
        bool coupled = right.contains(a.captured(1)) || a.captured(1) == b.captured(1) || word(between, a.captured(1));
        for (const auto &r : left)
            coupled = coupled || assigned(between, r);
        require(!coupled, "Coupled audio sample operations");
        if (operation == "fma") {
            require(left[0] == right[0], "Expected shared mixer gain");
            right = right.mid(1);
        }
        if (operation == "csflt") {
            require(left.last() == "124" && right.last() == "124", "Expected signed PCM scale");
            left = left.mid(0, 1);
            right = right.mid(0, 1);
        }
        const auto args = (left + right + QStringList{"&" + a.captured(1), "&" + b.captured(1)}).join(", ");
        body = body.left(a.capturedStart()) + lstrip(between, "\n") + "        " + helper + "(" + args + ");" + body.mid(b.capturedEnd());
    }
    return body;
}

QString pad8(const QString &pc) { return pc.rightJustified(8, '0'); }

QString fuseBufferLoop(QString source, const QString &prefix, const QString &first, const QString &latch) {
    const QStringList pcs{first, latch};
    std::map<QString, Match> functions;
    for (const auto &pc : pcs) {
        const auto match = search("(?s)void " + prefix + "_spu_func_" + pad8(pc) + R"(\(spu_context\* ctx\) \{(.*?)\n\})", source);
        require(match.has_value(), "Missing mixer buffer loop " + pc);
        functions[pc] = *match;
    }
    QString combined;
    for (const auto &pc : pcs)
        combined += functions[pc].captured(1);
    const auto regs = registers(reg, combined);
    const auto written = registers(reg + " = ", combined);
    const QString edge = R"(\{ ctx->pc = 0x([0-9A-F]+); g_spu_trampoline_fn = (\w+); return; \})";
    const QString guard = "#if defined(SPU_DIRECT_HOPS) && defined(__clang__) && !SPU_LS_DEBUG_HOOKS";
    QStringList lines{guard, "#pragma push_macro(\"return\")", "#undef return",
                      "static void mixer_buffer_" + first + "(spu_context* ctx, int at_latch) {"};
    for (int n : regs)
        lines.append(QString("    u128 r%1 = ctx->gpr[%1];").arg(n));
    lines.append("    if (at_latch) goto block_" + latch + ";");
    const auto transfer = [&](const Match &match) {
        const auto pc = match.captured(1);
        const auto symbol = match.captured(2);
        require(symbol == prefix + "_spu_func_" + pad8(pc), "Mixer loop PC and target differ");
        QString jump;
        if (pcs.contains(pc))
            jump = "if (spu_hop_direct_ok(ctx, " + symbol + ")) { g_spu_trampoline_fn = 0; ++ctx->steps; goto block_" + pc + "; } ";
        return "{ ctx->pc = 0x" + pc + "; " + jump + "g_spu_trampoline_fn = " + symbol + "; goto finish; }";
    };
    for (const auto &pc : pcs) {
        const auto body = functions[pc].captured(1);
        const auto edges = finditer(edge, body);
        require(edges.size() == (pc == first ? 1 : 2) && edges.front().captured(1) == (pc == first ? latch : first),
                "Unreviewed mixer loop edges");
        require(!search(R"(ctx->(?!gpr\[)|SPU_RET|spu_(?:drain|rdch|wrch)|return;|goto )", sub(edge, QString(), body)),
                "Unreviewed mixer loop operation");
        lines.append("block_" + pc + ":");
        lines.append(strip(sub(edge, transfer, sub(reg, "r\\1", body)), "\n"));
    }
    lines.append("finish:");
    for (int n : written)
        lines.append(QString("    ctx->gpr[%1] = r%1;").arg(n));
    lines += QStringList{"}", "#pragma pop_macro(\"return\")", "#endif"};
    for (const auto &pc : pcs) {
        const auto &match = functions[pc];
        const auto fast = "\n" + guard + "\n    if (ctx->ls == ctx->ls_store && g_spu_direct_hops > 0) {\n" +
                          QString("        mixer_buffer_%1(ctx, %2);\n        return;\n    }\n#endif").arg(first).arg(int(pc == latch));
        auto replacement = replace(match.captured(), match.captured(1), fast + match.captured(1), 1);
        if (pc == first)
            replacement = lines.join('\n') + "\n" + replacement;
        source = replace(source, match.captured(), replacement, 1);
    }
    return source;
}

struct Split { QString source, oracle, head, tail; };

Split joinSplitLoop(const QString &source, const QString &prefix, const QString &first, const QString &latch) {
    const auto function = [&](const QString &pc) {
        const auto found = findall("(?s)void " + prefix + "_spu_func_" + pc + R"(\(spu_context\* ctx\) \{(.*?)\n\})", source);
        require(found.size() == 1, "Expected one split loop function");
        return found.front();
    };
    const auto hop = [&](const QString &pc) {
        return "{ ctx->pc = 0x" + hex(pc.toUInt(nullptr, 16)) + "; g_spu_trampoline_fn = " + prefix + "_spu_func_" + pc + "; return; }";
    };
    const auto head = function(first);
    const auto tail = function(latch);
    const auto fall = "\n        " + hop(latch);
    const auto back = "if (ctx->gpr[31]._u32[0] == 0) " + hop(first);
    require(head.endsWith(fall) && count(head, "ctx->pc") == 1 && count(tail, back) == 1 && count(tail, hop(first)) == 1 &&
            !search("loc_|goto |SPU_RET|spu_drain_call", head + tail), "Unreviewed split loop");
    const auto joined = "\nloc_" + first + ":" + head.chopped(fall.size()) +
                        replace(tail, back, "if (ctx->gpr[31]._u32[0] == 0) goto loc_" + first + ";");
    const auto marker = "void " + prefix + "_spu_func_" + first + "(spu_context* ctx) {";
    require(count(source, marker + head + "\n}") == 1, "Expected one split loop head");
    const std::pair<QString, QString> pieces[] = {{first, "audio_split_" + first}, {latch, "audio_split_" + latch}};
    QString split;
    for (const auto &[pc, name] : pieces)
        split += "static void " + name + "(spu_context*);\n";
    for (const auto &[pc, original] : {std::pair{first, head}, std::pair{latch, tail}}) {
        auto body = original;
        for (const auto &[target, name] : pieces)
            body = replace(body, "g_spu_trampoline_fn = " + prefix + "_spu_func_" + target + ";", "g_spu_trampoline_fn = " + name + ";");
        split += "static void audio_split_" + pc + "(spu_context* ctx) {" + body + "\n}\n";
    }
    return {replace(source, marker + head + "\n}", marker + joined + "\n}", 1), split, pieces[0].second, pieces[1].second};
}

struct AudioJob {
    QString directory, pin, prefix, output;
    QStringList entries;
    Tails tails;
    Relocate relocate = [](const QString &pc) { return pc; };
    std::vector<std::pair<QString, QString>> bufferLoops;
    std::vector<std::pair<QString, QString>> splitLoops;
};

QString generate(const Workspace &w, const AudioJob &job, bool x86Rtz, bool arm64Local) {
    auto raw = readFile(job.directory + "/spu_recomp.c");
    raw.replace("\r\n", "\n");
    if (raw.startsWith("/* Auto-generated by BuzzPrepare -- do not edit by hand. */\n"))
        raw = liftBytes(job.directory + "/spu_recomp.c");
    auto crlf = raw;
    crlf.replace("\n", "\r\n");
    require(job.pin == sha256(raw) || job.pin == sha256(crlf), "Unreviewed " + job.output + " lift; audit before generation");
    auto source = QString::fromUtf8(raw);
    QString splitOracles;
    for (const auto &[entry, latch] : job.splitLoops) {
        const auto split = joinSplitLoop(source, job.prefix, job.relocate(entry), latch);
        source = split.source;
        splitOracles += split.oracle + "void buzz_audio_" + entry + "_split(spu_context* ctx) {\n    " + split.head + "(ctx);\n" +
                        "    while (g_spu_trampoline_fn == " + split.head + " || g_spu_trampoline_fn == " + split.tail + ")\n" +
                        "        g_spu_trampoline_fn(ctx);\n}\n";
    }
    const bool mixer = job.output == "native-audio-mixer";
    const bool atrac = job.output == "native-audio-atrac";
    QString kernel = "#include \"spu_context.h\"\n#include \"spu_helpers.h\"\n";
    QString oracle = kernel, baseline = kernel;
    if (x86Rtz)
        kernel = "#if defined(SPU_HELPERS_H) && (!defined(SPU_NATIVE_RTZ) || !defined(SPU_RTZ_RESULT_GUARD))\n"
                 "#error \"Audio RTZ definitions must precede forced SPU helper includes\"\n#endif\n"
                 "#define SPU_NATIVE_RTZ 1\n#define SPU_RTZ_RESULT_GUARD 1\n#include <immintrin.h>\n" + kernel;
    kernel += "#if defined(__aarch64__) && defined(BUZZ_AUDIO_COMPRESSOR_NEON)\n#include \"spu_arm_fp_state.h\"\n#include \"spu_neon_rtz.h\"\n#endif\n";
    for (const auto *op : {"fa", "fs", "fm", "fma", "fms", "fnms"})
        oracle += QString("#define spu_%1 spu_%1_ref\n").arg(op);
    if (x86Rtz)
        kernel += "#include \"native_audio_mixer_x86.h\"\n";
    else if (arm64Local && mixer)
        kernel += "#include \"native_audio_butterfly.h\"\n";
    for (const auto &entry : job.entries) {
        const bool mixerSimdEntry = x86Rtz && mixer && mixerSimd.count(entry);
        const bool atracSimdEntry = x86Rtz && atrac && atracSimd.count(entry);
        const auto actualEntry = job.relocate(entry);
        const auto name = job.prefix + "_spu_func_" + actualEntry;
        const auto marker = "void " + name + "(spu_context* ctx) {";
        require(count(source, marker) == 1, "Expected one reviewed leaf");
        const auto start = source.indexOf(marker);
        const auto end = index(source, "\n}", start) + 2;
        const auto body = source.mid(start + marker.size(), end - 2 - start - marker.size());
        QStringList tailExits;
        auto checked = body;
        const auto tails = job.tails.find(entry);
        if (tails != job.tails.end() && !tails->second.isEmpty()) {
            for (const auto &target : tails->second) {
                const auto targetPc = job.relocate(target);
                const auto symbol = job.prefix + "_spu_func_" + targetPc;
                const auto tail = "{ ctx->pc = 0x" + hex(targetPc.toUInt(nullptr, 16)) + "; g_spu_trampoline_fn = " + symbol + "; return; }";
                require(count(body, tail) == 1, "Expected one reviewed tail exit");
                tailExits.append(tail);
                checked = replace(checked, tail, "");
                const auto declaration = "extern void " + symbol + "(spu_context*);\n";
                kernel += declaration;
                oracle += declaration;
                baseline += declaration;
            }
        }
        require(!search(R"(spu_(?:df\w*|fesd|frds|fscr\w*|rdch|wrch|rchcnt|stop|halt)\(|spu_drain_call|g_spu_trampoline_fn)", checked),
                "Unreviewed FP mode, channel, call or tail exit");
        require(count(checked, "SPU_RET(ctx);") == (tailExits.isEmpty() ? 1 : 0) && !checked.contains("return;"),
                "Expected one return after the local loop");
        require(!search(R"(ctx->(?!gpr\[))", checked), "Unreviewed context access");
        const auto used = registers(reg, body);
        const auto written = registers(reg + " = ", body);
        auto local = sub(reg, "r\\1", body);
        const bool sampleLoop = x86Rtz && (loopShuffles.count(entry) || atracCopies.count(entry) || entry == "0003614C");
        if (sampleLoop) {
            local = optimizeSampleLoop(entry, local, actualEntry);
        } else if (mixerSimdEntry) {
            local = mixerSimdBody(entry, local);
        } else if (atracSimdEntry && (entry == "00033DE8" || entry == "000358B0")) {
            local = fuseSignedBytes(local, entry == "00033DE8" ? 8 : 16);
        } else if (atracSimdEntry && (entry == "00035030" || entry == "00034F38")) {
            const auto base = entry == "00035030" ? QString("r10") : QString("r4");
            const int expected = entry == "00035030" ? 7 : 8;
            const auto selectors = finditer("(r\\d+) = spu_cwd\\(" + base + ", (\\d+)\\);", local);
            bool aligned = selectors.size() == expected;
            for (const auto &selector : selectors)
                aligned = aligned && selector.captured(2).toInt() % 16 == 0;
            require(aligned, "Unexpected ATRAC word insertion");
            for (const auto &selector : selectors) {
                int hits = 0;
                local = sub(R"(spu_shufb\((r\d+), (r\d+), )" + selector.captured(1) + "\\)", "audio_insert_sample(\\1, \\2, sample_mask)", local, 0, &hits);
                require(hits == 1, "Unexpected ATRAC insertion selector use");
            }
            local = "\n    const __m128i sample_mask = audio_sample_mask(" + base + "._u32[0]);\n" + local;
        } else if (x86Rtz && entry == "0002FCD8") {
            local = pairIndependentQuads(local, true);
        } else if (atracSimdEntry && entry != "00035600") {
            local = pairIndependentQuads(local, false);
        }
        QString flush;
        for (int n : written)
            flush += QString("        ctx->gpr[%1] = r%1;\n").arg(n);
        flush += "#if defined(__aarch64__) && defined(BUZZ_AUDIO_COMPRESSOR_NEON)\n        buzz_arm_fp_restore(saved_fp);\n#endif\n";
        const auto baselineFlush = flush;
        const bool transpose = mixerSimdEntry && entry == "00004A4C";
        const bool scopedFp = x86Rtz && !transpose && (!sampleLoop || entry == "000368B8");
        if (scopedFp)
            flush += "        _mm_setcsr(saved_mxcsr);\n";
        if (!tailExits.isEmpty()) {
            for (const auto &tail : tailExits)
                local = replace(local, tail, "{\n" + flush + tail.mid(1));
        } else {
            local = replace(local, "        SPU_RET(ctx);", flush + "        SPU_RET(ctx);");
        }
        QString declarations;
        for (int n : used)
            declarations += QString("    u128 r%1 = ctx->gpr[%1];\n").arg(n);
        const auto reference = name + "_reference";
        const auto native = "buzz_audio_" + entry + "_local";
        kernel += "extern void " + reference + "(spu_context*);\nvoid " + native + "(spu_context* ctx) {\n";
        kernel += "    if (SPU_LS_DEBUG_HOOKS || ctx->ls != ctx->ls_store) { " + reference + "(ctx); return; }\n";
        kernel += "#if defined(__aarch64__) && defined(BUZZ_AUDIO_COMPRESSOR_NEON)\n    const buzz_arm_fp_state saved_fp = buzz_arm_fp_save();\n"
                  "    buzz_arm_fp_enter_rtz(saved_fp);\n#endif\n";
        if (transpose)
            kernel += "    if (!audio_fft_transpose_masks(ctx)) { " + reference + "(ctx); return; }\n";
        if (scopedFp)
            kernel += "    const unsigned saved_mxcsr = _mm_getcsr();\n"
                      "    _mm_setcsr((saved_mxcsr & ~_MM_ROUND_MASK) | _MM_ROUND_TOWARD_ZERO | 0x8040" +
                      QString(entry == "000368B8" ? " | _MM_MASK_MASK" : "") + ");\n";
        kernel += declarations + local + "\n}\n";
        oracle += "void buzz_audio_" + entry + "_oracle(spu_context* ctx) {" + body + "\n}\n";
        if (x86Rtz) {
            auto baselineBody = sub(reg, "r\\1", body);
            if (!tailExits.isEmpty()) {
                for (const auto &tail : tailExits)
                    baselineBody = replace(baselineBody, tail, "{\n" + baselineFlush + tail.mid(1));
            } else {
                baselineBody = replace(baselineBody, "        SPU_RET(ctx);", baselineFlush + "        SPU_RET(ctx);");
            }
            baseline += "extern void " + reference + "(spu_context*);\n";
            baseline += "void buzz_audio_" + entry + "_baseline(spu_context* ctx) {\n";
            baseline += "    if (SPU_LS_DEBUG_HOOKS || ctx->ls != ctx->ls_store) { " + reference + "(ctx); return; }\n";
            baseline += declarations + baselineBody + "\n}\n";
        } else {
            baseline += "void buzz_audio_" + entry + "_baseline(spu_context* ctx) {" + body + "\n}\n";
        }
        auto wrapper = "\nextern void " + native + "(spu_context*);\n"
                       "extern void buzz_audio_compressor_run(spu_context*, void (*)(spu_context*), void (*)(spu_context*), unsigned);\n"
                       "void " + name + "(spu_context* ctx) {\n" +
                       QString("    buzz_audio_compressor_run(ctx, %1, %2, %3u);\n}\n").arg(reference, native).arg(entry.toUInt(nullptr, 16));
        auto referenceBody = "void " + reference + "(spu_context* ctx) {" + body + "\n}\n";
        if (mixerSimdEntry || atracSimdEntry || !tailExits.isEmpty()) {
            referenceBody = "#pragma push_macro(\"return\")\n#undef return\n" + referenceBody + "#pragma pop_macro(\"return\")\n";
            wrapper = replace(wrapper, "\n}\n", "\n    return;\n}\n");
        }
        source = source.left(start) + referenceBody + wrapper + source.mid(end);
    }
    if ((x86Rtz || arm64Local) && mixer) {
        for (const auto &[first, latch] : job.bufferLoops)
            source = fuseBufferLoop(source, job.prefix, first, latch);
        const auto butterfly = job.relocate("00005048");
        const auto name = job.prefix + "_spu_func_" + butterfly;
        const auto marker = "void " + name + "(spu_context* ctx) {";
        const auto start = index(source, marker) + marker.size();
        const auto last = "goto loc_" + butterfly + ";";
        const auto end = index(source, last, start) + last.size();
        const auto loop = source.mid(start, end - start);
        require(!loop.contains("spu_drain_call") && count(loop, "spu_ls_write128(") == 8, "Unexpected mixer butterfly loop");
        const auto reference = name + "_reference";
        const QString local = "buzz_audio_00005048_local";
        source = source.left(start - marker.size()) + "void " + reference + "(spu_context* ctx) {" + loop + "\n}\n" +
                 "extern void " + local + "(spu_context*);\n" + marker +
                 "\n    buzz_audio_compressor_run(ctx, " + reference + ", " + local + ", 0x5048u);" + source.mid(end);
        oracle += "void buzz_audio_00005048_oracle(spu_context* ctx) {" + loop + "\n}\n";
        baseline += "void buzz_audio_00005048_baseline(spu_context* ctx) {" + loop + "\n}\n";
        const QString prefixCall = x86Rtz
            ? "        const unsigned saved = _mm_getcsr();\n"
              "        _mm_setcsr((saved & ~_MM_ROUND_MASK) | _MM_ROUND_TOWARD_ZERO | 0x8040);\n"
              "        audio_fft_butterfly_prefix(ctx, rounds);\n"
              "        _mm_setcsr(saved);"
            : "#if defined(__aarch64__) && defined(BUZZ_AUDIO_COMPRESSOR_NEON)\n"
              "        const buzz_arm_fp_state saved_fp = buzz_arm_fp_save();\n"
              "        buzz_arm_fp_enter_rtz(saved_fp);\n#endif\n"
              "        audio_fft_butterfly_local(ctx, rounds);\n"
              "#if defined(__aarch64__) && defined(BUZZ_AUDIO_COMPRESSOR_NEON)\n"
              "        buzz_arm_fp_restore(saved_fp);\n#endif";
        kernel += "extern void " + reference + "(spu_context*);\nvoid " + local + "(spu_context* ctx) {\n"
                  "    const unsigned rounds = ctx->gpr[22]._u32[0];\n"
                  "    if (!SPU_LS_DEBUG_HOOKS && ctx->ls == ctx->ls_store && rounds && rounds <= 1023) {\n" +
                  prefixCall + "\n    }\n    " + reference + "(ctx);\n}\n";
    }
    const auto out = w.root + "/analysis/" + job.output;
    writeText(out + "/spu_recomp.c", source);
    writeText(out + "/kernel.c", kernel);
    writeText(out + "/oracle.c", oracle + splitOracles);
    writeText(out + "/baseline.c", baseline);
    copyFile(job.directory + "/spu_recomp.h", out + "/spu_recomp.h");
    return out + "/spu_recomp.c";
}
} // namespace

AudioSources audioKernels(const Workspace &w, bool update102, bool x86Rtz, bool arm64Local) {
    require(!(x86Rtz && arm64Local), "--arm64-local and --x86-rtz select different kernels");
    const bool extra = x86Rtz || arm64Local;
    AudioSources sources;
    {
        AudioJob job;
        job.directory = w.root + "/analysis/mstream-modules/compressor";
        job.pin = update102 ? "c0b05e298d6f2e74bccd5d33d98aabfcaaf01bf5df4cdafcc90858dcf3b3d2d0"
                            : "c90383fcb4712df518ac193de96f858fb30ff30b776d410059aa3a3e3aa82ee0";
        job.prefix = "buzz_mstream_compressor";
        job.output = "native-audio-compressor";
        job.entries = {"0002FF18", "000301D8"};
        if (extra)
            job.entries.append("0002FCD8");
        if (update102)
            job.relocate = [](const QString &pc) {
                static const std::map<QString, QString> map{{"0002FF18", "00030198"}, {"000301D8", "00030450"}, {"0002FCD8", "0002FF58"}};
                return map.at(pc);
            };
        sources.compressor = generate(w, job, x86Rtz, arm64Local);
    }
    {
        AudioJob job;
        job.output = "native-audio-mixer";
        job.entries = {"0000B078", "0000C758", "0000C8D4", "00004E00", "00004F24", "0000513C", "000051F8"};
        if (extra)
            job.entries += mixerSimdOrder;
        job.tails = {{"0000B078", {"0000B100"}}, {"0000C758", {"0000C7E0"}}, {"0000C8D4", {"0000C95C"}},
                     {"00004E00", {"00004DC8", "00004EEC"}}, {"00004F24", {"00004FF0"}}, {"0000513C", {}},
                     {"000051F8", {"00004DA8"}}};
        for (const auto &[entry, tails] : mixerSimd)
            job.tails[entry] = tails;
        if (update102) {
            static const std::map<QString, QString> offsets{
                {"000047B4", "000047FC"}, {"00004890", "000048D8"}, {"000057EC", "00005834"}, {"00005890", "000058D8"},
                {"00004E00", "00004E48"}, {"00004DC8", "00004E10"}, {"00004EEC", "00004F34"},
                {"00004F24", "00004F6C"}, {"00005010", "00005058"}, {"00005048", "00005090"},
                {"00008400", "00008414"}, {"00008460", "00008488"}, {"0000C758", "0000C788"}, {"0000C7E0", "0000C810"},
                {"0000C8D4", "0000C904"}, {"0000C95C", "0000C98C"}, {"00008578", "000085A0"}, {"0000899C", "000089C8"},
                {"0000C65C", "0000C68C"}, {"0000C6C0", "0000C6F0"}, {"0000A504", "0000A538"}, {"0000A590", "0000A5C4"},
                {"0000B078", "0000B0A8"}, {"0000B100", "0000B130"},
                {"0000513C", "00005184"}, {"000051F8", "00005240"}, {"00004DA8", "00004DF0"},
                {"00004A4C", "00004A94"}, {"000053DC", "00005424"},
                {"00005524", "0000556C"}, {"000055B8", "00005600"}, {"000055DC", "00005624"},
                {"000059C0", "00005A08"}, {"00005BA4", "00005BEC"},
                {"0000A290", "0000A2C8"}, {"0000A338", "0000A370"},
                {"0000A214", "0000A24C"}, {"0000A27C", "0000A2B4"},
                {"0000AC1C", "0000AC4C"}, {"0000ACA4", "0000ACD4"}};
            job.directory = w.root + "/port/spu/spu_0001_at_00706600";
            job.pin = "ca82a9e658356c9fe11476d1d4050188e63df46c72a6d40993dfaed52df775eb";
            job.prefix = "spu_0001_at_00706600";
            job.tails["00004F24"] = {"00004EEC", "00005010"};
            job.relocate = [](const QString &pc) {
                const auto found = offsets.find(pc);
                require(found != offsets.end(), "Unreviewed 1.02 mixer address " + pc);
                return found->second;
            };
            job.bufferLoops = {{"3E74", "3EBC"}, {"3C18", "3C64"}, {"AB80", "ABA4"}, {"AFE4", "B008"}, {"6A54", "6A84"}, {"7BC8", "7C0C"}};
            job.splitLoops = {{"00004F24", "00004FF0"}};
        } else {
            job.directory = w.root + "/port/spu/spu_0001_at_0071D300";
            job.pin = "f198ca88edd7d30c393aa95656e5cb29ced60dedf393f128388373125a882e36";
            job.prefix = "spu_0001_at_0071D300";
            job.bufferLoops = {{"3E3C", "3E84"}, {"3BE0", "3C2C"}, {"AB50", "AB74"}, {"AFB4", "AFD8"}, {"6A24", "6A54"}, {"7BA0", "7BE4"}};
        }
        sources.mixer = generate(w, job, x86Rtz, arm64Local);
    }
    {
        AudioJob job;
        job.directory = w.root + "/analysis/mstream-modules/atrac";
        job.pin = update102 ? "d0002504b741c67c0bcd8072e290e18063f0026b3f97371cf286fe6454832eab"
                            : "0b864e850022c72359df119cd5aaff459f4efc5ac6c3ad5435c54b1abaa5a78e";
        job.prefix = "buzz_mstream_atrac";
        job.output = "native-audio-atrac";
        job.entries = {"00036538", "00036710"};
        if (x86Rtz)
            job.entries += atracSimdOrder;
        job.tails = {{"00036538", {"00036710"}}, {"00036710", {"000363E0", "00036988", "00036828"}}};
        for (const auto &[entry, tails] : atracSimd)
            job.tails[entry] = tails;
        if (update102)
            job.relocate = [](const QString &pc) { return hex(pc.toUInt(nullptr, 16) + 0x280, 8); };
        sources.atrac = generate(w, job, x86Rtz, arm64Local);
    }
    return sources;
}
} // namespace prepare::opt

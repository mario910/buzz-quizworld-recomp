// Offline transforms of the pinned SDK lifts. No guest code runs during preparation.
#include "common.h"
#include <QRegularExpression>
#include <QSaveFile>
#include <QFileInfo>
#include <set>

namespace prepare {
namespace {
using Rx = QRegularExpression;
using Match = QRegularExpressionMatch;
using Blocks = QMap<QString, QString>;
#include "quiztv_bindings.inc"
#include "quiztv_templates.inc"

QString digest(const QString &source) {
    return QString::fromLatin1(QCryptographicHash::hash(source.toUtf8(), QCryptographicHash::Sha256).toHex());
}

template<class F> QString transform(const QString &source, const Rx &pattern, F convert) {
    QString out;
    qsizetype start = 0;
    for (auto it = pattern.globalMatch(source); it.hasNext();) {
        auto m = it.next();
        out += QStringView(source).mid(start, m.capturedStart() - start);
        out += convert(m);
        start = m.capturedEnd();
    }
    return out + source.mid(start);
}

QStringList linesOf(const QString &source) {
    auto lines = source.split('\n');
    if (lines.last().isEmpty()) lines.removeLast();
    return lines;
}

const Rx reg(R"(ctx->gpr\[(\d+)\])");
const Rx label(R"((loc_[0-9A-F]{8}))");
const Rx effect(R"(spu_ls_(read|write)128\(ctx,)");

bool eligible(const QString &line) {
    static const Rx permitted(R"(^ *(?:ctx->gpr\[\d+\] = spu_\w+\([^;{}]*\);|spu_ls_write128\([^;{}]*\);|/\* nop \*/;|loc_[0-9A-F]{8}:|if \(ctx->gpr\[\d+\]\._u32\[0\] [!=]= 0\) goto loc_[0-9A-F]{8};)$)");
    return line.trimmed() == "/* branch hint (ignored) */;" ||
           (permitted.match(line).hasMatch() && !QString(line).remove(reg).remove(effect).contains("ctx"));
}

struct Registers {
    QString init, flush, local;
    Registers(const QString &block, const QString &type, int spaces, bool compact = false) {
        std::set<int> used, written;
        for (auto it = reg.globalMatch(block); it.hasNext();) {
            auto m = it.next();
            int id = m.captured(1).toInt();
            used.insert(id);
            if (QStringView(block).mid(m.capturedEnd(), 2) == u" =") written.insert(id);
        }
        QStringList loads, saves;
        const QString indent(spaces, ' '), eq = compact ? "=" : " = ";
        for (int id : used) {
            const QString r = "r" + QString::number(id), field = "ctx->gpr[" + QString::number(id) + "]";
            loads << indent + type + " " + r + eq + field + ";";
            if (written.count(id)) saves << indent + field + eq + r + ";";
        }
        init = loads.join('\n');
        flush = saves.join('\n');
        local = QString(block).replace(reg, "r\\1");
    }
};

// A later operation may move up only if it crosses no register dependency or control transfer.
QString vectorize(QString text, int job, bool skin = false) {
    static const Rx math(R"(^ *(r\d+) = spu_(fm|fma|fnms|fs|fcgt)\((r\d+(?:, r\d+){1,2})\);$)");
    static const Rx pair(R"(^ +(r\d+) = (?:(?:tv_shuffle|spu_shufb)\((r\d+), \2, (r\d+)\)|spu_cuflt\((r\d+), 155\));$)");
    static const Rx straight(R"(^ +(?:r\d+ = (?:spu_\w+|tv_shuffle)|tv_split|spu_ls_write128|tv_skin_\w+)\([^;{}]*\);$)");
    static const Rx reads(R"(\br\d+\b)"), writes(R"((?:\b(r\d+) = |&(r\d+)))");
    if (!skin) {
        if (job == 32 || job == 34) text.replace("spu_shufb(", "tv_shuffle(");
        text.replace("spu_gbh(", "tv_clip_bits(");
    }
    auto lines = linesOf(text);
    const auto &op = skin ? pair : math;
    for (int i = 0; i < lines.size(); ++i) {
        const auto a = op.match(lines[i]);
        if (!a.hasMatch()) continue;
        QSet<QString> touched, written;
        for (int j = i; j < lines.size() && j < i + (skin ? 12 : 10); ++j) {
            const auto &other = lines[j];
            if (skin ? (!other.isEmpty() && !straight.match(other).hasMatch())
                     : (other.contains("goto ") || other.endsWith(':'))) break;
            const auto b = op.match(other);
            const int key = skin ? 3 : 2;
            if (j > i && b.hasMatch() && a.captured(key) == b.captured(key) && !touched.contains(b.captured(1))) {
                auto args = skin ? b.capturedTexts().mid(2) : b.captured(3).split(", ");
                bool safe = true;
                for (const auto &arg : args) safe &= !written.contains(arg);
                if (safe) {
                    QString call;
                    if (skin) {
                        call = a.captured(3).isEmpty()
                            ? "tv_skin_weights(" + a.captured(4) + ", " + b.captured(4)
                            : "tv_skin_pair(" + a.captured(2) + ", " + b.captured(2) + ", " + a.captured(3);
                    } else {
                        const auto left = a.captured(3).split(", ");
                        require(left.size() == args.size(), "SPU arithmetic arity mismatch");
                        QStringList pairs;
                        for (int k = 0; k < args.size(); ++k)
                            pairs << "v8_pair(" + left[k] + ", " + args[k] + ")";
                        call = "tv_split(v8_" + a.captured(2) + "(" + pairs.join(", ") + ")";
                    }
                    lines[i] = "        " + call + ", &" + a.captured(1) + ", &" + b.captured(1) + ");";
                    lines[j].clear();
                    break;
                }
            }
            for (auto it = reads.globalMatch(other); it.hasNext();) touched.insert(it.next().captured());
            for (auto it = writes.globalMatch(other); it.hasNext();) {
                auto m = it.next();
                written.insert(m.captured(1) + m.captured(2));
            }
        }
    }
    return lines.join('\n');
}

QString lower(const QString &source, int job) {
    const auto lines = linesOf(source);
    QStringList out;
    int loops = 0;
    QHash<QString, int> counts;
    for (auto it = label.globalMatch(source); it.hasNext();) ++counts[it.next().captured()];
    for (int i = 0; i < lines.size();) {
        int start = i;
        while (i < lines.size() && eligible(lines[i])) ++i;
        if (i == start) { out << lines[i++]; continue; }
        auto block = lines.mid(start, i - start).join('\n');
        bool closed = i - start >= 16;
        for (auto it = label.globalMatch(block); closed && it.hasNext();) {
            const auto key = it.next().captured();
            closed = counts[key] == block.count(key);
        }
        if (!closed) { out << block; continue; }
        Registers r(block, "u128", 8);
        if (r.flush.isEmpty()) { out << block; continue; }
        r.local.replace(label, "fast_\\1");
        out << regionCode(r.init, vectorize(r.local, job), r.flush, block, QString::number(job),
                          QString::number(start + 1));
        loops += block.count("goto ");
    }
    require(loops, "No closed SPU loops");
    return out.join('\n').replace("#include \"native_image40_fp.h\"",
                                  "#include \"native_image40_fp.h\"\n#include \"locals.h\"") + '\n';
}

QString task(const QString &source) {
    require(digest(source) == "e022a857c5907f9cd5fc75696a8fe7d826f61f6ffff98c5602635de92deabc7c",
            "Review Quiz TV task 7");
    const QString entry = "void spu_0007_at_006B3D00_spu_func_000204F8(spu_context* ctx) {";
    const auto at = source.indexOf(entry), end = source.indexOf("        { ctx->pc = 0x20394;", at);
    require(at >= 0 && end > at, "Missing task bounds");
    const auto body = source.mid(at + entry.size(), end - at - entry.size());
    const auto lines = linesOf(body.mid(1));
    for (const auto &line : lines) require(eligible(line), "Unexpected SPU task effect");
    Registers r(body, "u128", 4, true);
    return source.left(at) + taskCode(body, r.init, vectorize(r.local, 0), r.flush, entry) + source.mid(end);
}

bool packetLine(const QString &line) {
    static const Rx permitted(R"(^    (?:ctx->gpr\[\d+\] = [^;{}]+|vm_write(?:32|64)\([^;{}]+\));$)");
    static const Rx call(R"(\b([a-zA-Z_]\w*)\()");
    static const QSet<QString> allowed{"vm_read8","vm_read16","vm_read32","vm_read64",
                                       "vm_write32","vm_write64","ppc_rlw64","ppc_rldicl","ppc_rldicr"};
    if (!permitted.match(line).hasMatch() || QString(line).remove(reg).contains("ctx")) return false;
    for (auto it = call.globalMatch(line); it.hasNext();)
        if (!allowed.contains(it.next().captured(1))) return false;
    return true;
}

QString packet(const QString &block, const QString &name) {
    Registers r(block, "uint64_t", 4);
    QString body = r.local.replace("vm_write", "tv_store");
    if (name == "tv_packet_00036800_16") {
        auto fast = QString(body).replace(Rx(R"(vm_read(16|32)\(r29 \+ (0x[0-9A-F]+)\))"),
                                           "__builtin_bswap\\1(VM_RAW_LD(uint\\1_t, r29 + \\2))");
        fast.replace("tv_store64(r30 + ", "tv_descriptor_store(r30 + ");
        require(fast.count("tv_descriptor_store") == 21 && fast.count("VM_RAW_LD") == 28,
                "Unexpected mesh descriptor spans");
        body = "    if (tv_descriptor_span(uint32_t(r29), uint32_t(r30))) {\n" + fast +
               "\n    } else {\n" + body + "\n    }";
    }
    return "static inline void " + name + "(ppu_context *ctx) {\n" + r.init + "\n" + body + "\n" + r.flush + "\n}\n";
}

QString packets(const QString &source, const QString &id, bool extended) {
    require(units.contains(id) && digest(source) == units[id].hash, "Review Quiz TV PPU unit " + id);
    const auto pcs = QString::fromLatin1(units[id].pcs).split(' ');
    const Rx fn(R"(^void func_([0-9A-F]{8})\()", Rx::MultilineOption);
    const Rx store(R"(vm_write(?:32|64)\(ctx->gpr\[(?!1\]))");
    QList<Match> matches;
    for (auto it = fn.globalMatch(source); it.hasNext();) matches << it.next();
    QString code, helpers;
    for (int n = 0; n < matches.size(); ++n) {
        const auto start = matches[n].capturedStart();
        const auto end = n+1 < matches.size() ? matches[n+1].capturedStart() : source.size();
        const auto body = source.mid(start, end - start);
        const auto pc = matches[n].captured(1);
        const bool selected = pcs.contains(pc.mid(3)) && (extended || pc != "0007164C");
        if (!extended && !selected) { code += body; continue; }
        const auto lines = linesOf(body);
        for (int i = 0; i < lines.size();) {
            int first = i;
            while (i < lines.size() && packetLine(lines[i])) ++i;
            if (i == first) { code += lines[i++] + '\n'; continue; }
            const auto block = lines.mid(first, i - first).join('\n');
            const bool use = extended ? ((selected && block.count("vm_write") >= 2) ||
                                         block.count("vm_write64(ctx->gpr[1] + ") >= 4)
                                      : block.count(store) >= 2;
            if (!use) { code += block + '\n'; continue; }
            const auto name = "tv_packet_" + pc + "_" + QString::number(first);
            helpers += packet(block, name);
            code += packetCall(name, block);
        }
    }
    require(!helpers.isEmpty(), "Missing PPU command builders");
    return source.left(matches.first().capturedStart()) + "#include \"packets.h\"\n" + helpers + code;
}

bool geometry(int job) { return job == 34 || job == 39; }

QString specialize(const QString &original, QString source, int job, bool brain) {
    // The animation jobs also select a per-SPU output buffer. LS 0x1C8
    // overlaps relocated instructions, exactly as it does in the EDGE jobs.
    if (brain && (job == 32 || job == 33 || job == 40)) {
        const QString lane = "ctx->gpr[3] = spu_ls_read128(ctx, 0x1C0);";
        require(source.count(lane) == 1, "Unexpected Brain lane read");
        source.replace(lane, lane + "\n        extern uint32_t spurs_job_get_spu_num(void);"
                                    "\n        ctx->gpr[3]._u32[2] = spurs_job_get_spu_num();");
    }
    for (const auto &k : kernels) {
        if (job != k.job) continue;
        const QString pc = brain ? brainImages[job].loops.value(k.pc) : QString(k.pc);
        if (pc.isEmpty()) continue;
        const QString name = "loc_0000" + pc, anchor = "fast_" + name + ":";
        auto start = original.indexOf(name + ":") + name.size() + 1;
        auto end = original.indexOf("goto " + name + ";", start);
        require(start > name.size() && end >= start && digest(original.mid(start, end-start)).startsWith(k.digest)
                && source.count(anchor) == 1, "Recheck SPU loop " + name);
        source.replace(anchor, "        if (tv_jobs_enabled) " + QString(k.call) + ";\n" + anchor);
    }
    if (geometry(job)) {
        const QString decoder = brain ? (job == 34 ? "00006198" : "00006638")
                                      : (job == 34 ? "000064E0" : "00006960");
        const auto entry = "void tv_job_" + QString::number(job) + "_spu_func_" +
                           decoder + "(spu_context* ctx) {";
        require(source.count(entry) == 1, "Missing index decoder");
        source.replace(entry, entry + R"(
        extern int tv_host_indices(spu_context*);
        if (tv_jobs_enabled && tv_locals == 1 && BUZZ_NATIVE_FP_MODE == 1 &&
            ctx->host_depth && tv_host_indices(ctx)) { SPU_RET(ctx); })");
    }
    return source.replace("#include \"locals.h\"", "#include \"locals.h\"\n#include \"jobs.h\"");
}

QString pcString(int n) { return QString::number(n, 16).toUpper().rightJustified(8, '0'); }

QString hostPair(int job, const Blocks &raw, Blocks &blocks, const QString &prefix, const Blocks &roots, bool brain) {
    const int offset = job == 34 ? 0 : (brain ? 0x4a0 : 0x480);
    const int begin = brain ? 0x53b8 : 0x5624, limit = brain ? 0x569c : 0x5954;
    const auto continuation = pcString((brain ? 0x60cc : 0x641c) + offset);
    const QString first = brain ? (job == 34 ? "D90" : "1108") : (job == 34 ? "E10" : "1180");
    const QString last = brain ? (job == 34 ? "DA0" : "1118") : (job == 34 ? "E20" : "1190");
    auto site = [&](QString link) {
        const auto line = "ctx->gpr[0] = spu_link(0x" + link + ");";
        QString found;
        for (auto it = blocks.cbegin(); it != blocks.cend(); ++it) {
            if (!it.value().contains(line)) continue;
            require(found.isEmpty(), "Ambiguous geometry link");
            found = it.key();
        }
        require(!found.isEmpty(), "Missing geometry link");
        return qMakePair(found, blocks[found].indexOf(line));
    };
    const auto start = site(first), end = site(last);
    require(roots[start.first] == roots[end.first], "Geometry pair crosses functions");
    auto after = blocks[end.first].indexOf('\n', end.second);
    require(after >= 0 && blocks.contains(continuation), "Missing geometry continuation");
    blocks[end.first].insert(after, "\ntv_pair_done:;");
    blocks[start.first].insert(start.second, pairCall(job == 34 ? "81" : "86", last));
    blocks[continuation].prepend(R"(
        extern void tv_check_cull(spu_context*);
        if (tv_locals == 2) tv_check_cull(ctx);
)");
    QStringList setup;
    for (auto it = raw.cbegin(); it != raw.cend(); ++it) {
        int addr = it.key().toInt(nullptr, 16) - offset;
        if (addr >= begin && addr < limit) setup << "viewport_" + it.key() + ":;" << it.value();
    }
    QString code = setup.join('\n');
    code.replace(Rx("ctx->pc = 0x\\w+; g_spu_trampoline_fn = " + prefix + "(\\w+); return;"),
                 "goto viewport_\\1;").replace("ctx->gpr[", "r[");
    require(!code.isEmpty() && !QString(code).remove("spu_ls_read128(ctx,").contains("ctx") &&
            !code.contains("return;"), "Unexpected viewport effects");
    auto result = viewportCode(pcString(begin + offset), code, pcString(limit + offset));
    if (brain) result.replace("r[80]=mode;", "r[81]=mode;");
    return result;
}

struct Branches {
    QString prefix;
    Rx edge;
    explicit Branches(int job)
        : prefix("tv_job_" + QString::number(job) + "_spu_func_"),
          edge("g_spu_trampoline_fn = " + prefix + "([0-9A-F]{8}); return;") {}
    QString rewrite(const QString &code, const QSet<QString> &inside = {}) const {
        return transform(code, edge, [&](const Match &m) {
            if (!inside.isEmpty() && !inside.contains(m.captured(1))) return m.captured();
            return "if (spu_hop_direct_ok(ctx, " + prefix + m.captured(1) +
                ")) { g_spu_trampoline_fn = 0; ++ctx->steps; goto entry_" + m.captured(1) + "; } " + m.captured();
        });
    }
};

QString compileStage(int job, const QStringList &members, const Blocks &raw, const QString &selector,
                     const Branches &branch, bool edgePart = false) {
    const QSet<QString> inside(members.cbegin(), members.cend());
    const auto pc = members.first(), name = "stage_" + pc, image = QString::number(job);
    QStringList entries;
    for (const auto &x : members) entries << "entry_" + x + ": {\n" + raw[x] + "\nreturn; }";
    const auto code = entries.join('\n');
    static const Rx field(R"(ctx->(?!pc\b|gpr\b)\w+)");
    static const Rx call(R"(\b(?!(?:SPU_RET|spu_ls_read128|spu_ls_write128)\()\w+\(ctx[,)])");
    require(!code.contains(field) && !code.contains(call) && !code.contains("ctx->gpr[0] ="),
            "Unexpected SPU stage effects " + pc);
    Registers r(code, "u128", 0, true);
    static const Rx straight(R"((?m)(?:^ +(?:r\d+ = spu_\w+\([^;]*\);|spu_ls_write128\([^;]*\);|/\* .*? \*/;)\n)+)");
    auto local = transform(r.local, straight, [&](const Match &m) { return vectorize(m.captured(), job) + '\n'; });
    if (edgePart) local.replace("spu_shufb(", "tv_shuffle(");
    local = branch.rewrite(local, inside).replace("return;", "goto commit;").replace("SPU_RET(ctx);", "goto link;");
    auto implementations = variantCode(name, "base", r.init, selector, local, r.flush);
    auto dispatch = name + "_base(ctx,start);";
    QString direct = local;
    if (edgePart || (geometry(job) && pc != "000023D0")) {
        const auto fast = vectorize(local, job, true);
        if (fast.contains("tv_skin_")) {
            direct = fast;
            implementations += variantCode(name, "paired", r.init, selector, fast, r.flush);
            dispatch.prepend(pairDispatch(image, pc, name));
        } else require(edgePart, "No skinning pairs in " + pc);
    }
    if (edgePart) {
        // A region can have many independent entry points. Avoid materializing
        // the union of their register sets for every short path. Keep the
        // vectorizer's dependency checks and write just the executed results.
        direct.replace(Rx(R"(\br(\d+)\b)"), "ctx->gpr[\\1]");
        implementations += variantCode(name, "direct", {}, selector, direct, {});
        dispatch.prepend("if (tv_skin_simd && __atomic_load_n(&tv_edge_regions, __ATOMIC_RELAXED) == 1) "
                         + name + "_direct(ctx,start); else ");
    }
    return stageCode(name, selector, branch.rewrite(code, inside), implementations, dispatch, pc, image);
}

// Keep calls, channels, publication and existing hand-written kernels in the
// outer flow. A connected arithmetic region shares one set of local registers.
// On an outgoing edge, commit those registers before resuming the outer flow.
void edgeRegions(int job, const QStringList &members, const Blocks &raw, Blocks &blocks,
                 const Branches &branch, QStringList &parts) {
    static const Rx unsafe(R"(ctx->(?!pc\b|gpr\b)\w+|\b(?!(?:SPU_RET|spu_ls_read128|spu_ls_write128)\()\w+\(ctx[,)]|ctx->gpr\[0\] =|spurs_job_|ctx->gpr\[\d+\]\.\w+\[\d+\] = )");
    static const Rx kernel(R"(\btv_(?:pair|check_cull|host_indices|inputs|project|indices)\()");
    QMap<QString, QStringList> neighbours;
    for (const auto &pc : members)
        if (!unsafe.match(raw[pc]).hasMatch() && !kernel.match(blocks[pc]).hasMatch())
            neighbours.insert(pc, {});
    for (const auto &pc : neighbours.keys()) {
        for (auto it = branch.edge.globalMatch(raw[pc]); it.hasNext();) {
            const auto target = it.next().captured(1);
            if (!neighbours.contains(target)) continue;
            neighbours[pc] << target;
            neighbours[target] << pc;
        }
    }
    while (!neighbours.isEmpty()) {
        QStringList todo{neighbours.firstKey()}, group;
        int size = 0;
        while (!todo.isEmpty()) {
            const auto pc = todo.takeLast();
            if (!neighbours.contains(pc)) continue;
            todo += neighbours.take(pc);
            group << pc;
            size += raw[pc].size();
        }
        if (size < 4096) continue;
        group.sort();
        const auto id = group.first();
        QStringList cases{"switch (start) {"}, exits;
        for (const auto &pc : group) {
            cases << "case 0x" + pc + ": goto entry_" + pc + ";";
            for (auto it = branch.edge.globalMatch(raw[pc]); it.hasNext();) {
                const auto target = it.next().captured(1);
                if (!group.contains(target) && !exits.contains(target)) exits << target;
            }
        }
        cases << "default: abort(); }";
        auto code = compileStage(job, group, raw, cases.join('\n'), branch, true);
        parts << code.replace("void flow_" + id + "(", "void edge_" + id + "(");
        QString resume;
        for (const auto &x : exits)
            resume += "\nif (g_spu_trampoline_fn == " + branch.prefix + x + ") { g_spu_trampoline_fn = "
                      + branch.prefix + x + "; return; }";
        for (const auto &pc : group)
            blocks[pc].prepend("if (__atomic_load_n(&tv_edge_regions, __ATOMIC_RELAXED)) {\nedge_" + id + "(ctx,0x" + pc +
                               ");" + resume + "\nreturn;\n}\n");
    }
}

QString fuse(const QString &original, const QString &source, int job, bool brain, bool music) {
    const auto selected = music ? musicImages[job].stages : brain ? brainImages[job].stages : stages[job];
    const Branches branch(job);
    const auto &prefix = branch.prefix;
    const Rx fn("^void " + prefix + R"(([0-9A-F]{8})\(spu_context\* ctx\) \{\n(.*?)^})",
                Rx::MultilineOption | Rx::DotMatchesEverythingOption);
    const Rx comments(R"(/\*.*?\*/)", Rx::DotMatchesEverythingOption);
    Blocks raw, blocks, roots;
    for (auto it = fn.globalMatch(original); it.hasNext();) {
        auto m = it.next();
        raw[m.captured(1)] = m.captured(2);
    }
    qsizetype start = -1, end = -1;
    for (auto it = fn.globalMatch(source); it.hasNext();) {
        auto m = it.next();
        if (start < 0) start = m.capturedStart();
        else require(source.mid(end, m.capturedStart()-end).remove(comments).trimmed().isEmpty(),
                     "Unexpected job function layout");
        end = m.capturedEnd();
        const auto key = m.captured(1);
        require(!blocks.contains(key), "Repeated job function " + key);
        blocks[key] = m.captured(2);
        roots[key] = key;
    }
    require(!blocks.isEmpty() && blocks.keys() == raw.keys(), "Unexpected SPU functions");
    // Only direct jumps share a function. Calls retain their host stack frames.
    auto root = [&](QString pc) {
        require(roots.contains(pc), "Missing direct SPU target " + pc);
        while (roots[pc] != pc) pc = roots[pc];
        return pc;
    };
    for (auto it = blocks.cbegin(); it != blocks.cend(); ++it) {
        for (auto edges = branch.edge.globalMatch(it.value()); edges.hasNext();) {
            const auto a = root(it.key()), b = root(edges.next().captured(1));
            roots[qMax(a,b)] = qMin(a,b);
        }
    }
    QMap<QString, QStringList> groups;
    for (const auto &key : blocks.keys()) {
        roots[key] = root(key);
        groups[roots[key]] << key;
    }
    for (const auto &key : selected) require(groups.contains(key), "Unexpected stage boundary " + key);
    QStringList parts{source.left(start), "#pragma push_macro(\"return\")\n#undef return"};
    if (music ? (job == 32 || job == 37 || job == 42) : geometry(job)) {
        require(music || brain || digest(original).startsWith(job == 34 ? "fae4805ed14eed76" : "7a397184211da3e0"),
                "Review Quiz TV geometry setup");
        parts << "#define TV_IMAGE " + QString::number(job) << "static void (*const tv_targets[])(spu_context*) = {";
        for (auto it = blocks.begin(); it != blocks.end(); ++it) {
            parts << "    [0x" + it.key() + "/4] = " + prefix + it.key() + ",";
            it.value().replace("spu_indirect_branch(ctx);", "tv_call_indirect(ctx);")
                      .replace("spu_drain_call(ctx,", "tv_finish_call(ctx,");
        }
        parts << "};" << "#include \"driver.h\"";
        if (!music) parts << hostPair(job, raw, blocks, prefix, roots, brain);
    }
    for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
        const auto name = "flow_" + it.key();
        const auto &members = it.value();
        QStringList cases{"switch (start) {"};
        for (const auto &x : members) cases << "case 0x" + x + ": goto entry_" + x + ";";
        cases << "default: abort(); }";
        const auto selector = cases.join('\n');
        if (selected.contains(it.key())) {
            if (music) {
                // Discard only trailing STOP padding after unconditional exits.
                for (const auto &pc : members) {
                    auto &block = raw[pc];
                    auto stop = block.indexOf("ctx->stop_code");
                    if (stop < 0) continue;
                    const auto exit = block.left(stop).trimmed().section('\n', -1).trimmed();
                    require(exit == "SPU_RET(ctx);" ||
                            (exit.startsWith("{ ctx->pc = ") && exit.endsWith("return; }")),
                            "Reachable STOP in Music stage " + pc);
                    block.truncate(stop);
                }
            }
            // Unreachable padding in the last basic block of Brain's skinning stage.
            if (brain && job == 34 && it.key() == "0000BE78") {
                auto &tail = raw[members.last()];
                const auto ret = tail.lastIndexOf("SPU_RET(ctx);");
                require(ret >= 0 && tail.mid(ret).count("spu_stop(ctx)") == 2, "Unexpected skinning tail");
                tail.truncate(ret + QStringLiteral("SPU_RET(ctx);").size());
            }
            parts << compileStage(job, members, raw, selector, branch);
        } else {
            if (music ? (job == 37 || job == 42) : geometry(job))
                edgeRegions(job, members, raw, blocks, branch, parts);
            parts << "static __attribute__((noinline)) void " + name + "(spu_context* ctx, unsigned start) {"
                  << selector;
            for (const auto &x : members)
                parts << "entry_" + x + ": {" << branch.rewrite(blocks[x]) << "return; }";
            parts << "}";
        }
        for (const auto &x : members)
            parts << "void " + prefix + x + "(spu_context* ctx) { " + name + "(ctx, 0x" + x + "); }";
    }
    parts << "#pragma pop_macro(\"return\")" << source.mid(end);
    return parts.join('\n');
}
} // namespace

void quizTvCodegen(const QStringList &args) {
    require(args.size() >= 3 && args.size() <= 5, "Expected transform, source, output, optional image and mode");
    const auto source = QString::fromUtf8(readFile(args[1])).replace("\r\n", "\n");
    QString result;
    if (args[0] == "task" && args.size() == 3) result = task(source);
    else if (args[0] == "packets" && (args.size() == 4 || args.value(4) == "--extended"))
        result = packets(source, args[3], args.size() == 5);
    else if (args[0] == "lower" && (args.size() == 4 || args.value(4) == "--jobs" ||
                                    args.value(4) == "--brain" || args.value(4) == "--music")) {
        int job = args[3].toInt();
        const bool music = args.value(4) == "--music";
        const bool brain = args.value(4) == "--brain";
        if (music) require(musicImages.contains(job) && digest(source) == musicImages[job].hash,
                           "Unrecognized Music job " + args[3] + ". Regenerate the game sources.");
        else if (brain) require(brainImages.contains(job) && digest(source) == brainImages[job].hash,
                                "Unrecognized Brain job " + args[3]);
        else require(stages.contains(job), "Unsupported SPU image");
        result = lower(source, job);
        if (args.size() == 5) {
            if (!music) result = specialize(source, result, job, brain);
            result = fuse(source, result, job, brain, music);
        }
    } else fail("Unknown Quiz TV transformation");
    const auto data = result.toUtf8();
    if (QFileInfo::exists(args[2]) && readFile(args[2]).replace("\r\n", "\n") == data) return;
    QSaveFile out(args[2]);
    require(out.open(QIODevice::WriteOnly) && out.write(data) == data.size() && out.commit(),
            "Cannot publish Quiz TV transformation");
}
} // namespace prepare

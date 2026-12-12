// Native port of tools/regional_ppu.py and the regional part of
// tools/codegen/generate-ppu-kernels.py on the native PPU lift. Each kernel is
// bound to a function whose normalized body matches a reviewed native
// signature, at the same region boundaries as the Python lift. The native
// lift splits the studio dispatcher into one function per command, so its
// targets are identified by their reviewed case bodies instead of the table.
#include "game_optimize.h"
#include "optimize_text.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <map>

namespace prepare::opt {
namespace {
const QString SEARCH = "002B6EF0", SLOTS = "002B6FC0", MATRIX = "002CBB58", OBJECT = "00283028", UNPACK = "0028FCA0",
              WEIGHTED = "002FBBD0", PLANES = "002C6444", PACK = "00287AD0", COLLECT = "00288118", STREAM = "0028A610",
              FILTER = "002C0244", TRACKS = "002DD350", SCENE_JOB = "0028876C", POSE = "002836F0", COMMAND = "00293000",
              DMA_RANGES = "002B6E20", ANIM_SLOT = "002DDAA0";
const QStringList JOBS = {PACK, COLLECT, STREAM, FILTER, TRACKS};
const QStringList SCENE = {SCENE_JOB, COMMAND, DMA_RANGES, ANIM_SLOT};
const std::map<QString, int> PERMUTE_COUNTS = {{"002719D0", 4}, {"0028F930", 3}, {"0028D870", 3}, {"002CACB8", 25}, {"002CF700", 4}};
const QString MATRIX_ISA = "defined(__FMA__) && defined(__SSSE3__) && defined(__SSE4_1__)";
const QString PERMUTE_ISA = "defined(__aarch64__) || (" + MATRIX_ISA + ")";

// Reviewed native bodies: EU 1.00, US 1.00 and 1.02 (updated layouts).
struct Shape {
    QString role, digest;
    bool updated;
};
const Shape shapes[] = {
    {"002719D0", "7f951a050aab52de571b3044f202f4a9f489298c69a5a9c4630d906211a10d94", false},
    {"00283028", "67710253fcc402778f895c5caaa0c0124bb4612e965a50510e620fa9f2c891dd", false},
    {"002836F0", "6429c7ed891f8dbbf3364c305b6d8f79e13fb7ef86f7aa3a4ef7a72c02f6e2f8", false},
    {"00287AD0", "4b16c1bbd959d320d60a2c87d8fff92230e10d49500e42195a686c5c1c046d7b", false},
    {"00288118", "aea6998babeaac6c3f77431b881a729b81a4b0b7387d154d46400d4d02f2c8dd", false},
    {"00288118", "cef981e758c061e12f68bb108fb19c5e538449637f78c3bab9d162a5e0670dec", true},
    {"0028876C", "74d831e8b5edefa6199ce2d17b50893f7c7e672297a0eb405740e1a3ed4929bc", false},
    {"0028876C", "b9c98e8ba13eeabdfc6163001838f0f30e8905c0c7f41a43dd828e7a93f76253", true},
    {"0028A610", "3cfb22f1ac33aa35a92f762fa87611ea5d27077c3f3f4567672068e7bc863583", false},
    {"0028A610", "336fc5361b19ea84d4e06553526457531e503ac44caaaf50282cd9403042cc15", true},
    {"0028D870", "f6d150143cb1dd05e6f9f84e8013d3c53a0f413150e7d0690726141f32d0f226", false},
    {"0028D870", "dc5ee44935dd140dc23ad4b72ca1bffe6e24b7710a7f69a2d11e5afc8d4deaf4", true},
    {"0028F930", "4ce8520d7745ce0b1575de8a119f29f4afbd9d7a054a44ea7c1e8116216af1bd", false},
    {"0028F930", "be360ec88e30a981fd0bd98ce6862335ca53dd6f860243f06a3e78b10bcd3fdc", true},
    {"0028FCA0", "7b0c8a9eb693b94f08af871388952f9eec71c2984af25017cff572ce58d10f1e", false},
    {"0028FCA0", "89789bf69af873a41ce5e3ae80b2128889ddc8861961d547ce4ec20a2451e2f8", true},
    {"002B6E20", "c2f1040fef494bee16df9ff51c505d281b6cc02b01dda188a35b439218783a2d", false},
    {"002B6EF0", "8777b6cc75bffba3c8ee75fb2163091531d46d9c5181f4d00c36a1678ba60c56", false},
    {"002B6FC0", "6220438e1e01f76afa9e3c914ae5b3d55763ce1e92c4b57a2699e83cdf181d3f", false},
    {"002C0244", "e1e7768002f4510cb15338221d736e275e4c540024e71c661ad86bea8482f269", false},
    {"002C6444", "d18cbed9c56b9269a08e541f9e5e313a2d86315cfba92b94e7fd9c7f9ae1d67f", false},
    {"002C6444", "57ba36fdb5bb2b044bc0c95b679494abd28b452a3acfdeab5d48a7291355cdb7", true},
    {"002CACB8", "9120b0d1922649ebbda707452ab6cc890f621a6e918c946c4bbac9e7cf64f9c8", false},
    {"002CACB8", "97ab2c6106f1db9d937942ae6bb648d06dabc374d8a2beb42ed95ce17a4e7803", true},
    {"002CBB58", "b20f2274255ed16277431afc44ece98fbf50958b70e05794da6434c845a2837b", false},
    {"002CF700", "89763fcee21a758d509c371e7153685462af0f1a74190f4d2082cab259763e40", false},
    {"002CF700", "0a8120e829d66afce7d4c0b521b4c40f8d32da9e77c6d066edddf81be06ac629", true},
    {"002DD350", "a84ad4b533838b56291bd1c437ac816e0fba9793892b4c452598e12650bb4c06", false},
    {"002DDAA0", "d2433e1141640f9ac2f565a874d0ff011d16a145a8eb4f3007a20a21d0464c19", false},
    {"002FBBD0", "e823bfaec9e03cb198aeb953d7c0a0d56b2820cc5642b32a8d37e4bc89cadd81", false},
    {"002FBBD0", "4d371845f5dbdf0f9c25c632f0b1038cc06a8c785722bd0ed5032f110f22517a", true},
};
// The animation-slot loop's increment block; its first callee ends the scan.
const QString ANIM_NEXT = "7e91f84cd5ad9ff6325bf4350fd808dac37d84ea6af33b625d308342e4b38563";
// Studio dispatcher (TOC displacements ignored): entry, loop head trampoline,
// record decode with the 24-case dispatch, and the command bodies the kernel
// folds or skips, by their position among the address-ordered cases.
const QString COMMAND_ENTRY = "4fea00f0f24702fe202b95548f950979205f4d34dad009bad88ac603101214cc";
const QString COMMAND_HEAD = "bb6e3b7b42a632989c091df368ef8b2b1ada924ba19ac219e44595e5d6dc2261";
const QString COMMAND_LOOP = "58fc0eff08fd06386a53d663392b8f81d2c7c4491bbef179f3b1a279f68e8db8";
struct Case {
    int index;
    QString digest;
};
const Case ADVANCE{1, "3677f1df23e9e8b10a42b8c0fc8ee4ff68c8f05ffcde636627bad4551855a92f"},
    MARK{12, "ee13bc6f81f59ad6e707eef719892682d024b9a0694bbee6785d3db3982b5bc6"},
    EFFECT{14, "f1874051fcfa22647bfd29a8bb88f13706a2c033ed9f2913e92c17965cfbd7e4"},
    CLEAR{15, "0e92a9b3b1a85669aed8076f9b39d1ea9c0b4eea37519c13986637dc00a08911"},
    AUDIENCE{20, "88a67081e381f840310cc0172bf7b70dc7236e711e455a139284086c3affc15f"};

// Label ordinals in the reviewed bodies; identical to the Python lift's.
const std::map<QString, int> LABEL_KEYS = {{"002B7054", 3}, {"00283128", 2}, {"00288A48", 11}, {"002B6E48", 0},
                                           {"00288160", 0}, {"002C02F0", 3}, {"002C0404", 8}, {"002C0384", 5},
                                           {"002DD3B0", 0}, {"002DD7E4", 19}};

const QString FUNCTION = R"((?ms)^void func_([0-9A-F]{8})\(ppu_context\* ctx\)\n\{\n.*?^\})";
const QString LABEL = R"((?m)^loc_([0-9A-F]{8}): ;$)";
const QString TOC = R"((vm_read32\(ctx->gpr\[2\] \+ )-(0x[0-9A-F]+)\))";
const QString CALL = R"(ctx->lr = 0x([0-9A-F]{8})u; func_([0-9A-F]{8})\(ctx\))";
const QString NOP = "    /* nop */;\n";

QString signature(QString body, bool anyToc = false) {
    body.replace(NOP, "");
    std::map<QString, QString> labels;
    for (const auto &pc : findall(LABEL, body))
        labels.emplace(pc, QString::number(labels.size()));
    body = sub("loc_([0-9A-F]{8})", [&](const Match &m) {
        const auto found = labels.find(m.captured(1));
        return "label_" + (found == labels.end() ? "external_" + m.captured(1) : found->second);
    }, body);
    std::map<QString, QString> callees;
    body = sub("func_[0-9A-F]{8}", [&](const Match &m) {
        return "function_" + callees.emplace(m.captured(0), QString::number(callees.size())).first->second;
    }, body);
    body = sub("case 0x[0-9A-F]{8}u:", "case:", body);
    body = sub(R"(/\* PPU dispatch 0x[0-9A-F]{8}u \*/)", "/* dispatch */", body);
    if (const auto first = search(TOC, body)) {
        const auto origin = first->captured(2).toUInt(nullptr, 16);
        body = sub(TOC, [&](const Match &m) {
            return m.captured(1) + (anyToc ? QString("toc)") : "toc[" + QString::number(qint64(origin) - qint64(m.captured(2).toUInt(nullptr, 16))) + "])");
        }, body);
    }
    body = sub("ctx->lr = 0x[0-9A-F]{8}u;", "ctx->lr = return_site;", body);
    return sha256(body);
}

QStringList callees(const QString &body) {
    QStringList out;
    for (const auto &pc : findall("func_([0-9A-F]{8})", body.mid(body.indexOf('\n'))))
        if (!out.contains(pc))
            out.append(pc);
    return out;
}

QString trampoline(const QString &pc) {
    return "{ g_trampoline_fn = +[](void* p) { func_" + pc + "(static_cast<ppu_context*>(p)); }; return; }";
}

QString guardedSimd(const QString &reference, const QString &kernel) {
    return "#if " + MATRIX_ISA + "\n    if ((_mm_getcsr() & 0x1f80) == 0x1f80) {\n        buzz::" + kernel +
           "(*ctx);\n    } else\n#endif\n    {\n" + reference + "    }\n";
}

struct Binding {
    QString body;
    bool updated;
    QStringList labels;
    QList<QStringList> calls; // {return site, callee}
    QStringList toc;
    QString endScan; // first function after the animation-slot scan

    // EU label -> the label at the same ordinal of this body.
    QString bind(const QString &fragment) const {
        return sub("loc_([0-9A-F]{8})", [&](const Match &m) { return "loc_" + labels.at(LABEL_KEYS.at(m.captured(1))); }, fragment);
    }
};

QString adaptPermutations(QString body, const QString &role) {
    const QString pattern =
        R"(    \{ const uint8_t\* a = \(const uint8_t\*\)&ctx->vr\[(\d+)\]; const uint8_t\* b = \(const uint8_t\*\)&ctx->vr\[(\d+)\]; )"
        R"(const uint8_t\* c = \(const uint8_t\*\)&ctx->vr\[(\d+)\]; uint8_t tmp\[16\]; for \(int i = 0; i < 16; i\+\+\) \{ uint8_t sel = c\[i\] & 31u; )"
        R"(tmp\[i\] = \(sel < 16\) \? a\[sel\] : b\[sel - 16\]; \} memcpy\(&ctx->vr\[(\d+)\], tmp, 16\); \})";
    const auto sites = finditer(pattern, body);
    require(sites.size() == PERMUTE_COUNTS.at(role), "Unexpected VPERM schedule at " + role);
    for (auto site = sites.crbegin(); site != sites.crend(); ++site) {
        const auto a = site->captured(1), b = site->captured(2), c = site->captured(3), dest = site->captured(4);
        const auto call = "    buzz::ppu_permute_bytes<" + QString(a == b ? "true" : "false") + ">(ctx->vr[" + dest + "], ctx->vr[" + a +
                          "], ctx->vr[" + b + "], ctx->vr[" + c + "]);";
        body = body.left(site->capturedStart()) + "#if " + PERMUTE_ISA + "\n" + call + "\n#else\n" + site->captured(0) + "\n#endif" +
               body.mid(site->capturedEnd());
    }
    return body;
}

// Region [first, last) replaced by a call that continues at the region end.
// Other lifted edges can still enter the middle of the region.
QString adaptJob(const Binding &b, const QString &role) {
    const auto &body = b.body;
    QString first, last, call;
    if (role == SCENE_JOB) {
        first = "loc_00288A48: ;";
        last = "    ctx->lr = 0x" + b.calls.at(5).at(0) + "u;";
        call = "buzz::ppu_finish_scene_job(*ctx, " + b.toc.at(5) + ", " + (b.updated ? "true" : "false") + ");";
    } else if (role == DMA_RANGES) {
        first = "loc_002B6E48: ;";
        last = "    ctx->gpr[28] = vm_read64(ctx->gpr[1] + -0x20);";
        call = "buzz::ppu_object_dma_ranges(*ctx);";
    } else if (role == PACK) {
        first = "    ctx->gpr[29] = vm_read32(ctx->gpr[5] + 0x0);";
        last = "    ctx->gpr[3] = vm_read32(ctx->gpr[3] + 0x0);";
        call = "buzz::ppu_pack_job_slots(*ctx);";
    } else if (role == STREAM) {
        first = b.updated ? "    ctx->gpr[12] = ppc_rlw64(ctx->gpr[26], 4, 0, 27, 0, 0);" : "    ctx->gpr[5] = ppc_rlw64(ctx->gpr[27], 4, 0, 27, 0, 0);";
        last = "    ctx->gpr[0] = vm_read64(ctx->gpr[1] + 0xD0);";
        call = "buzz::ppu_pack_stream_job<" + QString(b.updated ? "true" : "false") + ">(*ctx, " + b.toc.at(0) + ");";
    } else if (role == COLLECT) {
        first = "loc_00288160: ;";
        last = "    { int64_t a = (int32_t)ctx->gpr[29];";
        call = "buzz::ppu_collect_job_objects(*ctx, 0x" + b.calls.at(0).at(0) + ");";
    } else if (role == FILTER) {
        first = "loc_002C02F0: ;";
        last = "    ctx->gpr[0] = vm_read8(ctx->gpr[6] + 0x114);";
        call = R"(switch (buzz::ppu_filter_jobs(*ctx)) {
        case buzz::PpuJobFilter::special: goto loc_002C0404;
        case buzz::PpuJobFilter::finished: goto loc_002C0384;
        case buzz::PpuJobFilter::accepted: break;
        })";
    } else if (role == TRACKS) {
        first = "loc_002DD3B0: ;";
        last = "    ctx->gpr[0] = vm_read32(ctx->gpr[28] + 0x174);";
        call = "if (buzz::ppu_advance_tracks(*ctx)) goto loc_002DD7E4;";
    } else {
        require(role == ANIM_SLOT, "No reviewed region for " + role);
        last = "    ctx->gpr[4] = ppc_rldicl(ctx->gpr[10], 0, 32);";
        call = "if (!buzz::ppu_find_animation_slot(*ctx)) " + trampoline(b.endScan);
    }
    qsizetype start;
    if (first.isEmpty())
        start = index(body, "\n{\n") + 3; // the scan starts at the function entry
    else if (first.startsWith("loc_"))
        start = index(body, b.bind(first) + "\n") + b.bind(first).size() + 1;
    else
        start = index(body, first);
    const auto end = index(body, last, start);
    const auto head = role == COLLECT ? QString("if (!g_trampoline_fn) ") : QString();
    const auto join = "native_done_" + role;
    return body.left(start) + "    " + head + "{\n        " + b.bind(call) + "\n        goto " + join + ";\n    }\n" +
           body.mid(start, end - start) + join + ":\n" + body.mid(end);
}

QString adaptTransform(const Binding &b, const QString &role) {
    const auto &body = b.body;
    qsizetype start, end;
    QString kernel;
    if (role == POSE) {
        start = index(body, "    vmx_vmaddfp(&ctx->vr[5], &ctx->vr[27], &ctx->vr[11], &ctx->vr[5]");
        end = index(body, "    ctx->gpr[9] = vm_read32(ctx->gpr[31] + 0x0);", start);
        kernel = "ppu_finish_pose_rows";
    } else if (role == PLANES) {
        start = index(body, "    vmx_vnmsubfp(&ctx->vr[10], &ctx->vr[10], &ctx->vr[7], &ctx->vr[8]");
        end = index(body, "    (void)vmx_vcmpeqfp(&ctx->vr[3], &ctx->vr[10], &ctx->vr[10])", start);
        kernel = "ppu_refine_plane_lengths";
    } else if (role == OBJECT) {
        start = index(body, "\n", index(body, b.bind("loc_00283128: ;"))) + 1;
        end = index(body, "    { uint64_t ea = (ctx->gpr[9] + ctx->gpr[10]) & ~0xFULL; vm_raw_st16", start);
        kernel = "ppu_object_transform";
    } else if (role == UNPACK) {
        start = index(body, "    { const uint8_t* a = (const uint8_t*)&ctx->vr[13]; const uint8_t* b = (const uint8_t*)&ctx->vr[0];");
        end = index(body, "    { uint32_t* d = (uint32_t*)&ctx->vr[11];", start);
        kernel = "ppu_unpack_transform_rows";
    } else if (role == WEIGHTED && b.updated) {
        // Seven consecutive rows in the update share a bias register. The
        // first store in the function precedes setup of the remaining weights.
        start = index(body, "\n", index(body, "(ctx->gpr[9]) & ~0xFULL; vm_raw_st16")) + 1;
        end = index(body, "    ctx->gpr[0] = vm_read64(ctx->gpr[1] + 0xD0);", start);
        return body.left(start) + guardedSimd(body.mid(start, end - start), "ppu_accumulate_weighted_rows<true>") + body.mid(end);
    } else {
        require(role == WEIGHTED, "No reviewed transform for " + role);
        start = index(body, "\n", index(body, "(ctx->gpr[7]) & ~0xFULL; vm_raw_st16")) + 1;
        end = index(body, "    { uint32_t tmp = vm_read32(ctx->gpr[1] + 0x88);", start);
        kernel = "ppu_accumulate_weighted_rows";
    }
    const auto reference = body.mid(start, end - start);
    QString block;
    if (role == UNPACK)
        block = "#if " + MATRIX_ISA + "\n    buzz::" + kernel + "(*ctx);\n#else\n" + reference + "#endif\n";
    else
        block = guardedSimd(reference, kernel);
    if (role == OBJECT)
        block.replace("buzz::ppu_object_transform(*ctx);", "buzz::ppu_object_transform(*ctx, " + b.toc.at(2) + ");");
    return body.left(start) + block + body.mid(end);
}

QString adapt(const Binding &b, const QString &role, const QSet<QString> &searches) {
    const auto &body = b.body;
    if (PERMUTE_COUNTS.count(role))
        return adaptPermutations(body, role);
    if (role == COLLECT && !searches.contains(b.calls.at(0).at(1)))
        return body;
    if (JOBS.contains(role) || SCENE.contains(role))
        return adaptJob(b, role);
    if (role == OBJECT || role == UNPACK || role == WEIGHTED || role == PLANES || role == POSE)
        return adaptTransform(b, role);
    if (role == SEARCH)
        return body.left(index(body, "{") + 1) + "\n    buzz::ppu_record_search(*ctx);\n}";
    if (role == SLOTS) {
        const QString branch = "    if ((!((ctx->cr >> 2)";
        require(count(body, branch) == 1, "Unexpected slot preparation branch");
        return replace(body, branch, b.bind("    if (ctx->gpr[5] <= 4) {\n        buzz::ppu_prepare_slots(*ctx);\n        goto loc_002B7054;\n    }\n") + branch);
    }
    require(role == MATRIX, "No reviewed adapter for " + role);
    // Keep the lifted prologue, output stores, and continuation for both paths.
    const auto start = index(body, "    { uint64_t ea = (ctx->gpr[9]) & ~0xFULL; vm_raw_ld16");
    const auto end = index(body, "    { uint64_t ea = (ctx->gpr[10] + ctx->gpr[0]) & ~0xFULL; vm_raw_st16");
    return body.left(start) + guardedSimd(body.mid(start, end - start), "ppu_compose_matrix") + body.mid(end);
}

struct Site {
    QString file, pc, role;
    qsizetype start, end;
    bool updated;
};
} // namespace

void regionalKernels(const Workspace &w, const QString &completion, PpuAdapters &adapters) {
    std::map<QString, Shape> lookup;
    QSet<QString> roles;
    for (const auto &shape : shapes) {
        lookup.emplace(shape.digest, shape);
        roles.insert(shape.role);
    }
    // Every lifted function, with the completion adapter in place of its chunk.
    std::map<QString, QString> texts;
    std::map<QString, std::pair<QString, Match>> functions;
    for (const auto &chunk : QDir(w.root + "/port/recompiled").entryList({"ppu_recomp_*.cpp"}, QDir::Files, QDir::Name)) {
        const auto path = !completion.isEmpty() && QFileInfo(completion).fileName() == chunk ? completion : w.root + "/port/recompiled/" + chunk;
        texts[chunk] = readText(path);
        for (const auto &match : finditer(FUNCTION, texts[chunk]))
            functions.emplace(match.captured(1), std::pair{chunk, match});
    }
    const auto body = [&](const QString &pc) {
        const auto found = functions.find(pc);
        require(found != functions.end(), "Missing lifted function " + pc);
        return found->second.second.captured(0);
    };
    std::vector<Site> sites;
    QSet<QString> searches, commandLoops;
    for (const auto &[pc, entry] : functions) {
        const auto &[chunk, match] = entry;
        const auto text = match.captured(0);
        if (signature(text, true) == COMMAND_ENTRY) {
            const auto head = callees(text);
            if (head.size() == 2 && signature(body(head[1]), true) == COMMAND_HEAD && callees(body(head[1])).size() == 1)
                commandLoops.insert(callees(body(head[1]))[0]);
            continue;
        }
        const auto shape = lookup.find(signature(text));
        if (shape == lookup.end())
            continue;
        if (shape->second.role == SEARCH)
            searches.insert(pc);
        sites.push_back({chunk, pc, shape->second.role, match.capturedStart(), match.capturedEnd(), shape->second.updated});
    }
    // Studio dispatcher: the record decode loop and the commands it folds.
    QString commandTargets;
    if (commandLoops.size() == 1) {
        const auto loop = *commandLoops.begin();
        const auto loopBody = body(loop);
        const auto cases = findall("case 0x([0-9A-F]{8})u:", loopBody);
        bool reviewed = signature(loopBody, true) == COMMAND_LOOP && cases.size() == 24;
        QStringList targets;
        for (const auto &role : {EFFECT, AUDIENCE, MARK, CLEAR, ADVANCE}) {
            reviewed = reviewed && signature(body(cases.at(role.index)), true) == role.digest;
            if (reviewed)
                targets.append("0x" + QString::number(cases.at(role.index).toUInt(nullptr, 16), 16));
        }
        if (reviewed) {
            commandTargets = targets.join(", ");
            const auto &[chunk, match] = functions.at(loop);
            sites.push_back({chunk, loop, COMMAND, match.capturedStart(), match.capturedEnd(), false});
        }
    }
    std::map<QString, std::vector<Site>> byChunk;
    for (const auto &site : sites)
        byChunk[site.file].push_back(site);
    const auto dest = w.root + "/analysis/native-regional-ppu";
    QDir(dest).removeRecursively();
    std::map<QString, QStringList> mapped;
    for (auto &[chunk, chunkSites] : byChunk) {
        std::sort(chunkSites.begin(), chunkSites.end(), [](const Site &a, const Site &b) { return a.start > b.start; });
        auto text = texts.at(chunk);
        bool changed = false;
        for (const auto &site : chunkSites) {
            const auto original = text.mid(site.start, site.end - site.start);
            QString replacement;
            if (site.role == COMMAND) {
                const auto start = index(original, "\n{\n") + 3;
                const auto end = index(original, "    /* PPU dispatch ", start);
                replacement = original.left(start) + "    buzz::ppu_scene_command(*ctx, {" + commandTargets + "});\n" + original.mid(end);
            } else {
                Binding b{original, site.updated, findall(LABEL, original), {}, {}, {}};
                for (const auto &call : finditer(CALL, original))
                    b.calls.append({call.captured(1), call.captured(2)});
                for (const auto &toc : finditer(TOC, original))
                    b.toc.append(toc.captured(2));
                if (site.role == ANIM_SLOT) {
                    const auto next = callees(original).value(0);
                    require(signature(body(next)) == ANIM_NEXT, "Animation slot scan differs from the reviewed layout");
                    b.endScan = callees(body(next)).value(0);
                }
                replacement = adapt(b, site.role, searches);
            }
            if (replacement == original)
                continue;
            changed = true;
            mapped[site.role].append(site.pc);
            text = text.left(site.start) + replacement + text.mid(site.end);
        }
        if (!changed)
            continue;
        const QString anchor = "#include \"ppu_vmx.h\"";
        require(count(text, anchor) == 1, "Unexpected lifted preamble in " + chunk);
        text.replace(anchor, anchor + "\n#include \"native_ppu_records.h\"\n#include \"native_ppu_jobs.h\"\n#include \"native_ppu_scene.h\"\n#if " +
                                 PERMUTE_ISA + "\n#include \"native_ppu_permute.h\"\n#endif\n#if " + MATRIX_ISA +
                                 "\n#include \"native_ppu_transform.h\"\n#include \"native_ppu_columns.h\"\n#endif");
        writeText(dest + "/" + chunk, text);
        adapters.regionalSources.append(dest + "/" + chunk);
    }
    QJsonObject matched;
    for (const auto &[role, pcs] : mapped)
        matched[role] = QJsonArray::fromStringList(pcs);
    QStringList missing;
    for (const auto &role : roles + QSet<QString>{COMMAND})
        if (!mapped.count(role))
            missing.append(role);
    missing.sort();
    writeText(dest + "/mapping.json",
              QString::fromUtf8(QJsonDocument(QJsonObject{{"matched", matched}, {"unmatched", QJsonArray::fromStringList(missing)}})
                                    .toJson(QJsonDocument::Indented)));
    adapters.regionalStudio = mapped.count(COMMAND) ? "ON" : "OFF";
}
} // namespace prepare::opt

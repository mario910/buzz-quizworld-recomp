#include "game_generate.h"
#include "elf.h"
#include "ppu_emit.h"
#include "ppu_functions.h"
#include "spu_images.h"
#include "spu_lift.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <algorithm>
#include <optional>

namespace prepare {
namespace {
quint64 address(const QJsonValue &value) {
    bool ok = false;
    const auto number = value.toString().toULongLong(&ok, 0);
    require(ok, "Invalid native game generation address.");
    return number;
}

QString hex(quint64 number, int width = 0) {
    return QString::number(number, 16).rightJustified(width, '0');
}

QString hash(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

std::optional<quint32> virtualAddress(const ElfImage &elf, quint64 offset) {
    for (const auto &segment : elf.segments())
        if (segment.type == 1 && offset >= segment.offset && offset - segment.offset < segment.fileSize &&
            segment.address + (offset - segment.offset) <= 0xFFFFFFFF)
            return quint32(segment.address + (offset - segment.offset));
    return {};
}

struct Binding {
    quint32 opd, reference, string;
};

QMap<quint32, Binding> bindings(const QByteArray &bytes, const ElfImage &elf, const QString &name,
                               quint32 toc, const Cancel &cancel) {
    QMap<quint32, Binding> found;
    const auto nameBytes = name.toUtf8() + '\0';
    for (qsizetype pos = 0; (pos = bytes.indexOf(nameBytes, pos)) >= 0; ++pos) {
        cancelled(cancel);
        const auto string = virtualAddress(elf, pos);
        if (!string)
            continue;
        QByteArray key(4, Qt::Uninitialized);
        qToBigEndian(*string, key.data());
        for (qsizetype ref = 0; (ref = bytes.indexOf(key, ref)) >= 0 && ref <= bytes.size() - 8; ++ref) {
            if (ref % 4)
                continue;
            const auto mapped = virtualAddress(elf, ref);
            if (!mapped)
                continue;
            const auto opd = be32(bytes, ref + 4);
            const auto descriptor = elf.virtualBytes(opd, 8);
            if (descriptor.isEmpty())
                continue;
            const auto entry = be32(descriptor, 0);
            if (entry >= 0x10000 && entry < 0x700000 && be32(descriptor, 4) == toc)
                found.insert(entry, {opd, *mapped, *string});
        }
    }
    return found;
}

void replaceRequired(QString &source, const QString &before, const QString &after) {
    require(source.contains(before), "Host adapter source changed at " + before + ".");
    source.replace(before, after);
}

QMap<QString, QString> luaBindings(const ElfImage &elf, const QJsonArray &functions, bool us,
                                   const Cancel &cancel) {
    struct Signature { const char *old; int size; const char *digest; };
    const Signature signatures[] = {
        {"0046B388", 24, "354b4fa3a33381d09b2a6110e27c95f7ba86e78159a0d11c1e06aa1c54cd95d3"},
        {"0046B3A0", 64, "7c038c74437686c77f17f572d1f9825e63493c618a8d6739bdf2fad5409b4c41"},
        {"0046C3F0", 64, "3703112661f1a5ec27c0987cf23ee64e7c33d2b9108389b083bd2f4d3faeef06"},
        {"0047CD10", 16, "0417cd7232592b95b4900a03bebfec6eb8863ed743813c973c5d0c6f3509d04e"}
    };
    QMap<QString, QString> result{{"func_0046B8F8", us ? "func_0047E1B8" : "func_0047E590"}};
    for (const auto &signature : signatures) {
        QVector<quint64> matches;
        for (const auto &value : functions) {
            cancelled(cancel);
            const auto bound = value.toObject();
            const auto start = address(bound["start"]), end = address(bound["end"]);
            if (end >= start + signature.size && hash(elf.virtualBytes(start, signature.size)) == signature.digest)
                matches.append(start);
        }
        require(matches.size() == 1, "Missing or ambiguous disc Lua function " + QString::fromLatin1(signature.old) + ".");
        result.insert("func_" + QString::fromLatin1(signature.old), "func_" + hex(matches.first(), 8).toUpper());
    }
    return result;
}

QPair<QVector<quint32>, QVector<quint32>> queueCallers(const ElfImage &elf, const QJsonArray &imports,
                                                       const Cancel &cancel) {
    QSet<quint32> pushStubs, initStubs;
    for (const auto &value : imports) {
        const auto entry = value.toObject();
        if (entry["library"] != "cellSpurs")
            continue;
        const auto nid = address(entry["nid"]);
        if (nid == 0x8A85674D)
            pushStubs.insert(quint32(address(entry["stub"])));
        else if (nid == 0x011EE38B)
            initStubs.insert(quint32(address(entry["stub"])));
    }
    QVector<quint32> pushes, inits;
    for (const auto &segment : elf.segments()) {
        if (segment.type != 1 || !(segment.flags & 1))
            continue;
        const auto bytes = elf.fileBytes(segment.offset, segment.fileSize);
        for (qsizetype i = 0; i + 4 <= bytes.size(); i += 4) {
            if ((i & 0x3FFF) == 0)
                cancelled(cancel);
            const auto word = be32(bytes, i);
            if ((word & 0xFC000001) != 0x48000001)
                continue;
            const auto delta = ((word & 0x03FFFFFC) ^ 0x02000000) - 0x02000000;
            const auto pc = quint32(segment.address + i);
            const auto target = (word & 2) ? delta : pc + delta;
            if (pushStubs.contains(target))
                pushes.append(pc + 4);
            if (initStubs.contains(target))
                inits.append(pc + 4);
        }
    }
    require(pushes.size() == 3 && inits.size() == 2, "Unexpected game SPURS queue call sites.");
    return {pushes, inits};
}

void bindDiscHost(const QByteArray &bytes, const ElfImage &elf, const PpuAnalysis &analysis,
                  const QDir &sources, const QDir &output, bool us, const Cancel &cancel) {
    const auto read = [&](const QString &file) {
        return QString::fromUtf8(readFile(sources.filePath(file)));
    };
    const auto write = [&](const QString &file, const QString &text) {
        atomicWrite(output.absolutePath(), output.filePath(file), text.toUtf8(), cancel);
    };
    const auto toc = quint32(address(analysis.loader["entry_toc"]));
    const auto account = bindings(bytes, elf, "HasUserNpAccount", toc, cancel);
    const auto video = bindings(bytes, elf, "OpenStreamLocalised", toc, cancel);
    require(account.size() == 1 && video.size() == 1, "Cannot identify the disc frontend binding tables.");
    const auto lua = luaBindings(elf, findPpuFunctions(elf, analysis.functions, cancel), us, cancel);
    const auto &binding = account.first();
    write("frontend_policy.cpp", bindDiscFrontend(read("frontend_policy.cpp"), lua, binding.reference,
                                                  binding.string, binding.opd, account.firstKey()));

    static const QRegularExpression probe(R"rx(\{0x[0-9a-fA-F]+,"([^"]+)"\})rx");
    const auto original = read("boot_trace.cpp");
    const auto videoBase = video.cbegin()->reference;
    const QSet<QString> required{"Video.OpenStreamLocalised", "Video.PlayStream", "Video.IsStreamPlaying",
                                 "Video.IsStreamErrored", "NaviSlide.PresentMenu", "IncludeScript"};
    auto matches = probe.globalMatch(original);
    qsizetype end = 0;
    QString boot;
    QSet<QString> rebound;
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto name = match.captured(1);
        auto candidates = bindings(bytes, elf, name.section('.', -1), toc, cancel);
        if (name.startsWith("Video."))
            for (auto it = candidates.begin(); it != candidates.end();) {
                if (qAbs(qint64(it->reference) - videoBase) >= 0x200)
                    it = candidates.erase(it);
                else
                    ++it;
            }
        const auto entry = candidates.size() == 1 ? candidates.firstKey() : 0;
        require(entry || !required.contains(name), "Cannot bind disc frontend probe " + name + ".");
        if (entry)
            rebound.insert(name);
        boot += original.mid(end, match.capturedStart() - end);
        boot += "{0x" + hex(entry) + ",\"" + name + "\"}";
        end = match.capturedEnd();
    }
    require((required - rebound).isEmpty(), "Required disc frontend probes are missing from the host sources.");
    boot += original.mid(end);
    replaceRequired(boot, "func_0046B8F8", lua.value("func_0046B8F8"));
    write("boot_trace.cpp", boot);

    const auto [pushes, inits] = queueCallers(elf, analysis.imports, cancel);
    auto edge = read("edge_decompress.cpp");
    replaceRequired(edge, "0x00333340u", "0x" + hex(pushes[0], 8) + "u");
    write("edge_decompress.cpp", edge);
    auto queue = read("video_queue.cpp");
    replaceRequired(queue, "0x4906d4", "0x" + hex(pushes[1]));
    replaceRequired(queue, "0x490a30", "0x" + hex(pushes[2]));
    replaceRequired(queue, "0x490d84", "0x" + hex(inits[1]));
    write("video_queue.cpp", queue);
    auto stubs = read("stubs.cpp");
    replaceRequired(stubs, "sys_timer_register_usleep_wait(0x0028AA8Cu, 30, 0x1A0u);",
                    us ? "sys_timer_register_usleep_wait(0x00288870u, 30, 0x1A0u);"
                       : "sys_timer_register_usleep_wait(0x00288BE0u, 30, 0x1A0u);");
    write("stubs.cpp", stubs);
}

// These sites are in the three hash-verified executables accepted by identify().
// Keep the original loader and selector, including their pack enablement checks.
void adaptSoloPacks(const QDir &dir, const QString &family, const Cancel &cancel) {
    struct Sites {
        QByteArray registerFile, rankedReturn, assignTypes, singleChoice;
    };
    const auto sites = family == "quizworld-eu100" ? Sites{"001419B0", "0010E44C", "0010E35C", "0010E4C8"} :
                       family == "quizworld-us100" ? Sites{"00141828", "0010E28C", "0010E19C", "0010E308"} :
                                                    Sites{"0015569C", "0010DA24", "0010D938", "0010DAA4"};
    const auto fileBranch = "    if (((ctx->cr >> 1) & 1)) { goto loc_" + sites.registerFile + "; }\n";
    const auto rankedCall = "    ctx->lr = 0x" + sites.rankedReturn + "u; func_";
    bool fileDone = false, rankDone = false;
    for (const auto &name : dir.entryList({"ppu_recomp_*.cpp"}, QDir::Files, QDir::Name)) {
        cancelled(cancel);
        const auto path = dir.filePath(name);
        auto source = readFile(path);
        bool changed = false;
        if (source.contains(fileBranch)) {
            require(!fileDone && source.count(fileBranch) == 1, "Ambiguous AddRoundFile branch.");
            // PackageData.AddRoundFile: r24 is the registration result, r26 the
            // resolved pack ID and r22 the local round-file index. The native
            // solo loader joins enabled categories to files by (pack, index).
            // Preserve the disc and official DLC paths for IDs 1..100.
            QByteArray registration = R"cpp(    {
        const uint32_t pack = (uint32_t)ctx->gpr[26];
        const int32_t roundFile = (int32_t)ctx->gpr[22];
        const bool registered = (uint8_t)ctx->gpr[24] != 0;
        if (registered && pack > 100 && pack <= 9999 && roundFile > 0 &&
            vm_read32(ctx->gpr[1] + 0xB0) != 0)
            goto loc_@register;
    }
)cpp";
            source.replace(fileBranch, fileBranch + registration.replace("@register", sites.registerFile));
            fileDone = changed = true;
        }
        const auto call = source.indexOf(rankedCall);
        if (call >= 0) {
            const auto next = source.indexOf('\n', call) + 1;
            require(!rankDone && source.count(rankedCall) == 1 &&
                    source.mid(next).startsWith("    goto loc_" + sites.assignTypes + ";") &&
                    source.contains("loc_" + sites.singleChoice + ": ;"), "Unexpected solo round selector.");
            // No ranked category has a registered round. Reuse the game's
            // single-choice path (r0 = index) before it assigns the type.
            QByteArray fallback = R"cpp(    if ((ctx->gpr[23] == 18 || ctx->gpr[23] == 19) &&
        vm_read32(ctx->gpr[1] + 0x80) == vm_read32(ctx->gpr[1] + 0x84)) {
        const uint32_t first = vm_read32(ctx->gpr[20] + 0x78);
        if (first && vm_read32(ctx->gpr[20] + 0x7C) > first && vm_read32(first + 4) == 100) {
            fprintf(stderr, "[solo] No matching challenge categories. Using the disc round.\n");
            ctx->gpr[0] = 0;
            goto loc_@single;
        }
    }
)cpp";
            source.insert(next, fallback.replace("@single", sites.singleChoice));
            rankDone = changed = true;
        }
        if (changed)
            atomicWrite(dir.path(), path, source, cancel);
        if (fileDone && rankDone)
            return;
    }
    fail("Missing solo pack registration or selection code.");
}

void canonicalUsImages(QDir images, const Cancel &cancel) {
    struct Alias { quint32 actual, canonical; const char *digest; };
    const Alias aliases[]{
        {0x716D80, 0x717B80, "1293590f024afd1f25c4fbf2984ccdac9086253d1c26bfd56e4a35de77642c75"},
        {0x71C500, 0x71D300, "58aeb9e122f05a90b12169f01317543e440c3ebdc231d227b8c8724fa1f0bf43"},
        {0x72CB80, 0x72D980, "602845be51ad13fdc6c3afb921b61c07a0c9b0ce6811525a6eaa30d6abf2c9e1"},
        {0x736300, 0x737100, "f049c47e203fa94a855d3c3446546167ddd1d7364b9caef0fe08e41d4bc8b012"},
        {0x737180, 0x737F80, "dfef313c710665f8c64b12bfe9ad688af4baa6cf29f80990a939d746643e8eb5"},
        {0x739380, 0x73A180, "def638dc7109a070dd750cde834075aecb1f7444076bd34880018dddbf00408d"},
        {0x7FE980, 0x7FF780, "97ed747bc902ed1023695d6d0a765bbf67a983977747d34d52f908dad4be2b5e"},
        {0x809280, 0x80A080, "4923f234865f8a7d2bedede1b6f968cf18f0f4809127d9662d97ab8d1df4edfd"}
    };
    for (size_t i = 0; i < std::size(aliases); ++i) {
        const auto path = [&](quint32 offset) {
            return QStringLiteral("spu_%1_at_%2.elf").arg(i, 4, 10, QLatin1Char('0')).arg(hex(offset, 8).toUpper());
        };
        const auto from = path(aliases[i].actual), to = path(aliases[i].canonical);
        require(fileHash(images.filePath(from), cancel) == aliases[i].digest, "US embedded SPU image hash differs.");
        require(images.rename(from, to), "Cannot assign US embedded SPU image role.");
    }
}
} // namespace

QString bindDiscFrontend(QString source, const QMap<QString, QString> &lua,
                         quint32 reference, quint32 stringAddress, quint32 opd, quint32 code) {
    for (auto it = lua.cbegin(); it != lua.cend(); ++it)
        replaceRequired(source, it.key(), it.value());
    // The bumper texture lookup is only mapped for EU 1.02. Report no texture on both 1.00 discs.
    replaceRequired(source, "func_002C51E0(call)", "call->gpr[3]=0");
    replaceRequired(source, "0x833098", "0x" + hex(reference));
    replaceRequired(source, "0x6e5980", "0x" + hex(stringAddress));
    replaceRequired(source, "0x83f008", "0x" + hex(opd));
    replaceRequired(source, "0x12b760", "0x" + hex(code));
    return source;
}

QJsonObject generateGameSources(const QByteArray &executable, const QString &title,
                                const QString &firmware, const QString &portSources,
                                const QString &directory, const Log &log, const Cancel &cancel) {
    const auto digest = hash(executable);
    const auto family = identify(title, digest);
    validateFirmware(firmware);
    const auto target = QFileInfo(directory).absoluteFilePath();
    const auto parent = QFileInfo(target).absolutePath();
    require(!QFileInfo::exists(target) && !QFileInfo(target).isSymLink(), "Game source output directory already exists.");
    require(QDir().mkpath(parent), "Cannot create game source output parent.");
    rejectLinks(parent, target);
    QTemporaryDir staging(QDir(parent).filePath(".game-sources-XXXXXX"));
    require(staging.isValid(), "Cannot create game source staging directory.");
    const QDir output(staging.path());
    const ElfImage elf(executable);
    const auto analysis = analyzePpu(elf, cancel);
    require(!analysis.imports.isEmpty(), "No firmware import stubs in the identified game executable.");
    quint64 codeEnd = 0;
    for (const auto &entry : analysis.imports)
        codeEnd = std::max(codeEnd, address(entry.toObject()["stub"]) + 32);
    writePpuAnalysis(analysis, output.filePath("analysis"), "EBOOT", cancel);
    if (log)
        log("Generate PPU sources.");
    const auto ppu = emitPpuProgram(elf, output.filePath("port/recompiled"), false, cancel, codeEnd);
    adaptSoloPacks(QDir(output.filePath("port/recompiled")), family, cancel);
    if (log)
        log("Generate embedded SPU, job, and MultiStream sources.");
    const auto images = output.filePath("analysis/spu-images"), spu = output.filePath("port/spu");
    const auto imageReport = extractSpuImages(executable, images, cancel);
    const bool disc = family != "quizworld-102-verified";
    if (family == "quizworld-us100")
        canonicalUsImages(QDir(images), cancel);
    liftSpuWorkloads(images, spu, disc ? "BuzzDisc100Probe" : "BuzzQuizWorld102", cancel);
    const auto jobs = liftSpuRawJobs(executable, title, spu, cancel);
    const auto modules = liftMultiStream(executable, title, firmware, output.filePath("analysis/mstream-modules"), cancel);
    if (disc) {
        if (log)
            log("Bind host code to the original disc executable.");
        bindDiscHost(executable, elf, analysis, QDir(portSources),
                     QDir(output.filePath("analysis/host-disc100/port")), family == "quizworld-us100", cancel);
    }
    const QJsonObject manifest{
        {"format", "buzz-native-game-sources"}, {"version", 1}, {"family", family}, {"title_id", title},
        {"elf_sha256", digest}, {"ppu", ppu}, {"spu_images", imageReport.size()},
        {"raw_jobs", jobs.size()}, {"mstream_modules", modules.size()}
    };
    atomicWrite(output.path(), output.filePath("analysis/game-generation.json"), QJsonDocument(manifest).toJson(), cancel);
    cancelled(cancel);
    require(!QFileInfo::exists(target) && !QFileInfo(target).isSymLink() && QDir().rename(output.path(), target),
            "Cannot publish generated game sources.");
    staging.setAutoRemove(false);
    return manifest;
}
} // namespace prepare

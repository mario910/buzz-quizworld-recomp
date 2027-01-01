#include "elf.h"
#include "game_optimize.h"
#include "ppu_emit.h"
#include "spu_images.h"
#include "spu_lift.h"
#include <QDir>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <algorithm>
#include "game_catalog.h"
#include "hle_nids.h"

namespace prepare {
QJsonObject generateDesktopSources(const QString &elfPath, const QString &out, const QString &port,
                           const QString &firmware, const Cancel &cancel, const QString &title) {
    const auto bytes = readFile(elfPath);
    const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    const auto profile = desktopProfile(title, digest);
    const bool tv = !profile.isEmpty();
    const auto disc = profile["title"].toString();
    const bool original = profile["adapter"] == "quiztv-100";
    if (!port.isEmpty())
        require(tv, "Expected a reviewed desktop executable");
    const ElfImage elf(bytes);
    const auto analysis = analyzePpu(elf);
    quint64 end = 0;
    for (const auto &entry : analysis.imports)
        end = std::max(end, entry.toObject()["stub"].toString().toULongLong(nullptr, 0) + 32);
    require(end > 32, "No PPU import stubs");
    const QFileInfo target(out);
    require(!target.exists() && !target.isSymLink(), "Choose a new output directory");
    QTemporaryDir stage(target.absolutePath() + "/.probe-XXXXXX");
    require(stage.isValid(), "Cannot create probe directory");
    const auto root = stage.path();
    writePpuAnalysis(analysis, root + "/analysis", "EBOOT");
    const auto images = extractSpuImages(bytes, root + "/images");
    liftSpuWorkloads(root + "/images", root + "/port/spu", "Probe");
    QJsonArray jobs;
    if (tv)
        jobs = liftSpuRawJobs(bytes, disc, root + "/port/spu");
    const auto ppu = emitPpuProgram(elf, root + "/port/recompiled", tv, {}, end);
    // Keep the emitted abort after the startup call. Never treat a zero word as a NOP.
    if (original || profile["adapter"] == "brain") {
        const auto examples = ppu["examples"].toArray();
        require(examples.size() == 1, "Review the Quiz TV startup instruction coverage");
        const auto issue = examples.first().toObject();
        require(ppu["unsupported"].toInt() == 1 && ppu["unresolved"].toInt() == 0 &&
                issue["pc"] == "0x00010254u" && issue["word"] == "0x00000000u",
                "Unexpected startup instruction coverage");
    } else if (profile["adapter"] == "music") {
        require(ppu["unsupported"].toInt() == 0 && ppu["unresolved"].toInt() == 0,
                "Unexpected Music Quiz instruction coverage");
    }
    opt::PpuAdapters adapters;
    if (original) opt::regionalKernels({root, {}}, {}, adapters);
    QJsonObject report{{"elf_sha256", QString::fromLatin1(digest)}, {"ppu", ppu},
                       {"images", images}, {"jobs", jobs}, {"imports", analysis.imports.size()}};
    if (tv) {
        report.insert("title_id", disc);
        report.insert("game_version", profile["version"]);
    }
    if (!port.isEmpty()) {
        cancelled(cancel);
        if (!original) {
            const auto media = profile["media"].toObject();
            const auto pushes = media["video_push_returns"].toArray();
            require(pushes.size() == 2, "Incomplete media bindings");
            auto returns = QByteArray::number(media["inflate_return"].toInt());
            if (media.contains("inflate_alternate"))
                returns += ", " + QByteArray::number(media["inflate_alternate"].toInt());
            atomicWrite(root, root + "/analysis/media/edge_decompress.cpp",
                        "#include \"framework/media/edge_decompress.h\"\n"
                        "extern \"C\" void buzz_edge_stats(unsigned* jobs, unsigned long long* bytes) { buzz::media::edge_stats(jobs, bytes); }\n"
                        "bool buzz_edge_inflate(ppu_context* ctx) { return buzz::media::inflate_item<" + returns + ">(ctx); }\n", cancel);
            atomicWrite(root, root + "/analysis/media/video_queue.cpp",
                        "#include \"framework/media/video_queue.h\"\n"
                        "bool buzz_video_queue_push(ppu_context* ctx) { return buzz::media::push<" +
                        QByteArray::number(pushes[0].toInt()) + ", " + QByteArray::number(pushes[1].toInt()) + ">(ctx); }\n"
                        "void buzz_register_video_queue() { buzz::media::register_video_queue<" +
                        QByteArray::number(media["video_init_return"].toInt()) + ">(); }\n", cancel);
        }
        writeHleNids(QDir(port).absoluteFilePath("../ps3recomp"), root + "/port/recompiled/ppu_hle_nids.cpp", cancel);
        if (original && !firmware.isEmpty())
            report["audio"] = liftMultiStream(bytes, disc, firmware, root + "/analysis/audio", cancel);
    }
    cancelled(cancel);
    const auto manifest = desktopGame(profile["game"].toString())["manifest"].toString("probe.json");
    atomicWrite(root, root + "/" + manifest, QJsonDocument(report).toJson());
    require(QDir().rename(root, target.absoluteFilePath()), "Cannot publish probe");
    stage.setAutoRemove(false);
    return report;
}
} // namespace prepare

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
QJsonObject generateQuizTv(const QString &elfPath, const QString &out, const QString &port,
                           const QString &firmware, const Cancel &cancel) {
    const auto bytes = readFile(elfPath);
    const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    const bool tv = matchesQuizTv("BCES00305", digest);
    if (!port.isEmpty())
        require(tv, "Expected a reviewed Quiz TV executable");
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
        jobs = liftSpuRawJobs(bytes, "BCES00305", root + "/port/spu");
    const auto ppu = emitPpuProgram(elf, root + "/port/recompiled", tv, {}, end);
    // Keep the emitted abort after the startup call. Never treat a zero word as a NOP.
    if (tv) {
        const auto examples = ppu["examples"].toArray();
        require(examples.size() == 1, "Review the Quiz TV startup instruction coverage");
        const auto issue = examples.first().toObject();
        require(ppu["unsupported"].toInt() == 1 && ppu["unresolved"].toInt() == 0 &&
                issue["pc"] == "0x00010254u" && issue["word"] == "0x00000000u",
                "Unexpected Quiz TV coverage, inspect the startup code");
    }
    opt::PpuAdapters adapters;
    opt::regionalKernels({root, {}}, {}, adapters);
    QJsonObject report{{"elf_sha256", QString::fromLatin1(digest)}, {"ppu", ppu},
                       {"images", images}, {"jobs", jobs}, {"imports", analysis.imports.size()}};
    if (tv) {
        report.insert("title_id", "BCES00305");
        report.insert("game_version", "1.00");
    }
    if (!port.isEmpty()) {
        cancelled(cancel);
        writeHleNids(QDir(port).absoluteFilePath("../ps3recomp"), root + "/port/recompiled/ppu_hle_nids.cpp", cancel);
        if (!firmware.isEmpty())
            report["audio"] = liftMultiStream(bytes, "BCES00305", firmware, root + "/analysis/audio", cancel);
    }
    cancelled(cancel);
    atomicWrite(root, root + "/probe.json", QJsonDocument(report).toJson());
    require(QDir().rename(root, target.absoluteFilePath()), "Cannot publish probe");
    stage.setAutoRemove(false);
    return report;
}
} // namespace prepare

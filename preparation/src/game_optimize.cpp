#include "game_optimize.h"
#include "optimize_text.h"
#include <QJsonDocument>
#include <map>

namespace prepare {
namespace {
QString onOff(bool value) { return value ? "ON" : "OFF"; }

// Ordered -D assignments; a later assignment of the same option wins, as on
// the CMake command line of the legacy build.
struct Options {
    std::vector<std::pair<QString, QString>> values;
    void set(const QString &name, const QString &value) { values.emplace_back(name, value); }
    void set(const QString &name, bool value) { set(name, onOff(value)); }
    QStringList list() const {
        QStringList out;
        for (const auto &[name, value] : values)
            out.append("-D" + name + "=" + value);
        return out;
    }
};
} // namespace

GameOptimization optimizeGame(const QString &generated, const QString &portSources, const Log &log, const Cancel &cancel) {
    const opt::Workspace w{QDir(generated).absolutePath(), QDir(portSources).absolutePath()};
    const auto generation = QJsonDocument::fromJson(readFile(w.root + "/analysis/game-generation.json")).object();
    const auto family = generation["family"].toString();
    const bool eu = family == "quizworld-eu100", us = family == "quizworld-us100", update = family == "quizworld-102-verified";
    require(eu || us || update, "Unknown generation family");
    const auto step = [&](const QString &message) {
        cancelled(cancel);
        if (log)
            log(message);
    };
    Options options;
    step("Generating the reviewed SPU image adapters.");
    opt::image36(w);
    opt::image7(w);
    opt::image39(w);
    auto image40 = opt::image40(w);
    options.set("PORT_IMAGE36_SOURCE", w.root + "/analysis/native-image36/spu_recomp.c");
    options.set("PORT_IMAGE7_SOURCE", w.root + "/analysis/native-image7/spu_recomp.c");
    options.set("PORT_IMAGE39_SOURCE", w.root + "/analysis/native-image39-kernels/spu_recomp.c");

    // Stage F: the EU/US disc geometry lift qualifies for the whole-job profile.
    step("Generating the reviewed geometry adapters.");
    const auto geometryLift = opt::sha256(opt::liftBytes(w.root + "/port/spu/buzz_job_6eba/spu_recomp.c"));
    const bool phase2 = geometryLift == "5368d1c2e3cdea0e6e3eb594e69cc7404b46980977aadbcbc3b5b9db6edff812";
    const auto elf = generation["elf_sha256"].toString();
    const bool geometryJobProfile = phase2 &&
        ((eu && elf == "6b07344c81a669174586ea637634f3b522eb91a7824e9e88623581b88d0405a8") ||
         (us && elf == "fb78b9e6d30ba5eaa76b7e31bc3afa838736dcb5cde40fc602a628f2305ebb5d"));
    QString geometry;
    if (geometryJobProfile)
        geometry = opt::geometryPhase3(w);
    else if (phase2)
        geometry = opt::geometryPhase2(w);
    else
        geometry = opt::stagef(w, update);
    if (geometryJobProfile || update)
        image40 = opt::animationRuntime(w, image40);
    options.set("PORT_GEOMETRY_SOURCE", geometry);
    options.set("PORT_IMAGE40_SOURCE", image40);
    options.set("PORT_NATIVE_JOB_DEFAULTS", geometryJobProfile);
    options.set("PORT_ANIMATION_JOB_DEFAULT", update ? QString("1") : QString());
    options.set("PORT_NATIVE_JOB_PROFILE", QString(us && (geometryJobProfile || update) ? "us100-vulkan-native-v1" : "eu100-vulkan-native-v1"));

    // desktop_adapters.py with the options build-windows.ps1 selects.
    const bool optimized = geometryJobProfile;
    const bool nativeVideo = update;
    const bool updateMedia = update;
    const bool nativeRecords = optimized || nativeVideo;
    const bool media = optimized || updateMedia;
    step("Generating the reviewed PPU adapters.");
    const auto ppu = opt::ppuAdapters(w, eu, us || update);
    if (!ppu.completion.isEmpty())
        options.set("PORT_COMPLETION_SOURCE", ppu.completion);
    options.set("PORT_PPU_KERNEL_DIR", ppu.kernelDir);
    options.set("PORT_SPU_RECORDS_DIR", nativeRecords ? opt::spuRecords(w) : QString());
    options.set("PORT_STUDIO_SOURCE", QString());
    options.set("PORT_REGIONAL_PPU_SOURCES", ppu.regionalSources.join(';'));
    options.set("PORT_REGIONAL_STUDIO", ppu.regionalStudio);
    QString video, compressor, mixer, atrac;
    if (media || nativeVideo) {
        step("Generating the reviewed media adapters.");
        video = opt::videoIdct(w);
    }
    if (media) {
        const auto audio = opt::audioKernels(w, updateMedia, true);
        compressor = audio.compressor;
        mixer = audio.mixer;
        atrac = audio.atrac;
    }
    options.set("PORT_VIDEO_IDCT_SOURCE", video);
    options.set("PORT_AUDIO_COMPRESSOR_SOURCE", compressor);
    options.set("PORT_AUDIO_MIXER_SOURCE", mixer);
    options.set("PORT_AUDIO_ATRAC_SOURCE", atrac);
    const bool renderer = true;
    for (const auto *option : {"BUZZ_RENDERER_CPU_REFINEMENTS", "BUZZ_RENDERER_VERTEX_FETCH", "BUZZ_RENDERER_TEXTURE_SNAPSHOT",
                               "BUZZ_RENDERER_DIRECT_DRAW", "BUZZ_RENDERER_CONSTANT_RANGES", "BUZZ_RENDERER_VERTEX_STREAM",
                               "BUZZ_RENDERER_INDEX_FUSION", "BUZZ_RENDERER_PACKED_FUSION", "BUZZ_VK_DESCRIPTOR_BATCH",
                               "BUZZ_VK_UNIFORM_REUSE", "BUZZ_RSX_READY_CHECK", "BUZZ_PPU_WORD_WAIT"})
        options.set(option, renderer);
    const bool geometryCpu = optimized || update;
    for (const auto *option : {"BUZZ_GEOMETRY_CULL_COMPACT", "BUZZ_GEOMETRY_INDEX_CACHE", "BUZZ_GEOMETRY_BOUNDED_SKIN",
                               "BUZZ_GEOMETRY_COARSE_CLIP", "BUZZ_GEOMETRY_HOST_COMMANDS"})
        options.set(option, geometryCpu);
    options.set("BUZZ_GEOMETRY_INDEX_CACHE", geometryCpu);
    for (const auto *option : {"BUZZ_RSX_METHOD_FASTPATH", "BUZZ_RSX_PARK_WAKE", "BUZZ_RENDERER_STATE_PACKETS",
                               "BUZZ_RENDERER_PIPELINE_LOOKUP", "BUZZ_RENDERER_INDEX_PREPARE", "BUZZ_VK_DESCRIPTOR_WRITES",
                               "BUZZ_VK_DRAW_STATE", "BUZZ_VK_BATCH_UPLOAD", "BUZZ_GEOMETRY_INDEX_SEQUENTIAL",
                               "BUZZ_GEOMETRY_INDEX_BATCHED", "BUZZ_GEOMETRY_DEFERRED_CLIP", "BUZZ_GEOMETRY_LAZY_ATTRIBUTES",
                               "BUZZ_RENDERER_WAIT_TRACE", "BUZZ_SPURS_EXECUTION_TRACE", "BUZZ_PRODUCER_DEPENDENCY_TRACE",
                               "BUZZ_PPU_WORD_WAIT_TRACE"})
        options.set(option, false);
    if (update) {
        options.set("BUZZ_SPURS_DIRECT_INPUTS", true);
        for (const auto *option : {"BUZZ_GEOMETRY_INDEX_SEQUENTIAL", "BUZZ_GEOMETRY_INDEX_BATCHED", "BUZZ_GEOMETRY_DEFERRED_CLIP",
                                   "BUZZ_GEOMETRY_LAZY_ATTRIBUTES"})
            options.set(option, true);
    }
    options.set("BUZZ_GEOMETRY_MOBILE_KERNELS", update);
    for (const auto *option : {"BUZZ_RSX_METHOD_FASTPATH", "BUZZ_RENDERER_STATE_PACKETS", "BUZZ_RENDERER_PIPELINE_LOOKUP",
                               "BUZZ_RENDERER_INDEX_PREPARE", "BUZZ_VK_DESCRIPTOR_WRITES", "BUZZ_VK_DRAW_STATE"})
        options.set(option, renderer);
    const bool nativeRuntime = eu || us || update;
    options.set("BUZZ_SPURS_PUBLISH_SETTLE", nativeRuntime);
    options.set("BUZZ_SPU_ATOMIC_LOCK_TRIM", nativeRuntime);
    options.set("BUZZ_SPU_LIST_PUT_LEAN", nativeRuntime);
    options.set("BUZZ_CRI_MPV", QString(nativeRuntime && !video.isEmpty() ? "1" : "0"));

    // build-windows.ps1 options after the adapter list.
    options.set("BUZZ_DMA_DIAGNOSTICS_OPTIN", true);
    options.set("BUZZ_GEOMETRY_SCALAR_GATHER", optimized || update);
    options.set("BUZZ_AUDIO_X86_RTZ", optimized || updateMedia);
    options.set("BUZZ_SPU_DIRECT_HOPS", true);
    options.set("BUZZ_GEOMETRY_CULL_COMPACT", true);
    options.set("BUZZ_GEOMETRY_INDEX_CACHE", optimized || update);
    options.set("BUZZ_GEOMETRY_HOST_COMMANDS", optimized || update);
    options.set("BUZZ_GEOMETRY_ZERO_VERTEX_PADDING", optimized || update);
    options.set("BUZZ_IMAGE39_NATIVE_REQUEST", optimized || update);
    options.set("BUZZ_IMAGE39_NATIVE_BOUNDS", optimized || update);
    GameOptimization result;
    result.cmakeOptions = options.list();
    result.manifest = QJsonObject{{"native_jobs", geometryJobProfile},
                                  {"geometry_job_profile", geometryJobProfile},
                                  {"animation_job_profile", geometryJobProfile || update}};
    return result;
}
} // namespace prepare

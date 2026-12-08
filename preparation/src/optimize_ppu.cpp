// Native port of tools/codegen/generate-native-completion.py on the native PPU
// lift. The completion, slot-selector and slot-join bodies are pinned on the
// native text: each is the reference lift's reviewed body instruction for
// instruction, with callee-saved registers restored from their stack slots
// instead of copies taken at entry.
#include "game_optimize.h"
#include "optimize_text.h"
#include <QDirIterator>
#include <QJsonDocument>
#include <QJsonObject>

namespace prepare::opt {
namespace {
struct Completion {
    QString version, entry, pin, selector, selectorPin, wait, ready, marker;
};
const Completion completions[] = {
    {"102", "0026A8A0", "93514a73cc28b15e303b4abeabca18622b41676f2a7a4fff77192160bb50db05", "0026BEEC",
     "37f12815963f0a5c9c4fc7b13585395c5fdc4f60a0a639d451efb5cbc59d12db", "0026BF68", "0026BFB8",
     "#define BUZZ_COMPLETION_UPDATE102 1\n"},
    {"100", "00268108", "eb3aa68bcc08cc6d93ef0502358d1781fc89d2e8afb47c17d2bea9eda2b60f22", "002699F4",
     "76910590c32a276e1aa5aaa4e26d545887d4d1db2a93f4a5531a1b7f61e35668", "00269A74", "00269AC4",
     "#define BUZZ_COMPLETION_DISC100 1\n"},
    {"us100", "002689D0", "cb0a25b299805867170b4470ff5828994b70bc9af7719f61ecf88ea50e8e8ba6", "0026A2BC",
     "ff596cddddaa5d6b975e82d1bc8ed1a29c06016245bcc686b73cf9ab93558e5c", "0026A33C", "0026A38C",
     "#define BUZZ_COMPLETION_US100 1\n"},
};

// Slot join (port/native_join.h). try_wait is the event-flag stub each
// executable's completion function calls first.
struct Join {
    QString version, join, pin, wait, lock, unlock, tryWait, retire, waitLr, lockLr, retireLr, unlockLr;
};
const Join joins[] = {
    {"100", "00269C08", "9c1cb0722c4cca6d93c788943b04d97efe6ee55b3a196ef09ee14200b43e0796", "00267EC0", "006A64D4", "006A64F4",
     "006A4214", "00268028", "00269C70", "00269C80", "00269C8C", "00269CA0"},
    {"us100", "0026A4D0", "811aa561bbf9ba8b5009ef65214e201c6bb9c70d26a0fd6e2a4ca8eab5d04abc", "00268788", "006A56E4", "006A5704",
     "006A3444", "002688F0", "0026A538", "0026A548", "0026A554", "0026A568"},
    {"102", "0026C030", "b766f3f854c62edea8a8b54750f6ff9106ebffae59295b627277d706b6fb90ff", "0026A66C", "0068F38C", "0068F3AC",
     "0068CF6C", "0026A7C4", "0026C094", "0026C0A4", "0026C0B0", "0026C0C4"},
};

QString function(const QString &address) { return "(?ms)^void func_" + address + R"(\(ppu_context\* ctx\)\n\{\n.*?^\})"; }

QString orderedJoin(const QString &output, const QString &version) {
    const Join *p = nullptr;
    for (const auto &join : joins)
        if (join.version == version)
            p = &join;
    require(p != nullptr, "No reviewed slot join profile");
    const auto match = search(function(p->join), output);
    require(match && sha256(match->captured(0)) == p->pin, "Slot join differs from the reviewed " + version + " profile");
    const auto reference = replace(match->captured(0), "func_" + p->join + "(", "func_" + p->join + "_reference(", 1);
    auto code = QString(R"(
#include "native_join.h"
void func_@join(ppu_context* ctx) {
    static const int mode = [] { const char* e = getenv("BUZZ_JOIN_ORDERED");
        int value = e ? atoi(e) : 1;
        fprintf(stderr, "[join-ordered] mode=%d\n", value); return value; }();
    if (!mode) { func_@join_reference(ctx); return; }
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
    if (vm_read8(slot + 0x790) != 0 && (int64_t)vm_read64(slot + 0x780) == seq) {
        const bool peeked = buzz_join_wait_set(flag);
        if (!peeked) {  // no non-consuming probe: original order
            ctx->gpr[3] = slot;
            ctx->lr = 0x@wait_lr; func_@wait(ctx); DRAIN_TRAMPOLINE(ctx);
        }
        ctx->gpr[4] = 0;
        ctx->gpr[3] = mutex;
        ctx->lr = 0x@lock_lr; func_@lock(ctx); DRAIN_TRAMPOLINE(ctx);
        ctx->gpr[2] = vm_read64(ctx->gpr[1] + 0x28);
        bool retire = !peeked;
        bool joined = !peeked;
        if (peeked && vm_read8(slot + 0x790) != 0 && (int64_t)vm_read64(slot + 0x780) == seq) {
            // Consume the completion inside the mutex the dependency setup uses.
            vm_write16(ctx->gpr[1] + 0x70, 1);
            ctx->gpr[3] = flag;
            ctx->gpr[4] = ctx->gpr[1] + 0x70;
            ctx->gpr[5] = 1;
            ctx->lr = 0x@lock_lr; func_@try_wait(ctx); DRAIN_TRAMPOLINE(ctx);
            ctx->gpr[2] = vm_read64(ctx->gpr[1] + 0x28);
            // Busy: a completion check under this mutex already consumed the
            // bit and retired the lap; only the in-flight bytes remain.
            retire = (uint32_t)ctx->gpr[3] == 0;
            joined = true;
        }
        if (retire) {
            ctx->gpr[3] = slot;
            ctx->lr = 0x@retire_lr; func_@retire(ctx); DRAIN_TRAMPOLINE(ctx);
        }
        if (joined) {
            vm_write8(slot + 0x791, 0);
            vm_write8(slot + 0x790, 0);
        }
        ctx->gpr[0] = 0;
        ctx->gpr[3] = mutex;
        ctx->lr = 0x@unlock_lr; func_@unlock(ctx); DRAIN_TRAMPOLINE(ctx);
        ctx->gpr[2] = vm_read64(ctx->gpr[1] + 0x28);
    }
    // Epilogue exactly as the original.
    ctx->gpr[0] = vm_read64(ctx->gpr[1] + 0xA0);
    ctx->gpr[29] = saved29;
    ctx->gpr[31] = saved31;
    ctx->lr = ctx->gpr[0];
    ctx->gpr[1] = ctx->gpr[1] + 0x90;
}
)");
    for (const auto &[key, value] : {std::pair<QString, QString>{"@try_wait", p->tryWait}, {"@wait_lr", p->waitLr}, {"@lock_lr", p->lockLr},
                                     {"@retire_lr", p->retireLr}, {"@unlock_lr", p->unlockLr}, {"@join", p->join}, {"@wait", p->wait},
                                     {"@lock", p->lock}, {"@unlock", p->unlock}, {"@retire", p->retire}})
        code.replace(key, value);
    return output.left(match->capturedStart()) + reference + code + output.mid(match->capturedEnd());
}

QString completion(const Workspace &w) {
    struct Candidate {
        const Completion *profile;
        QString path, text;
        Match match;
    };
    std::vector<Candidate> candidates;
    QStringList chunks = QDir(w.root + "/port/recompiled").entryList({"ppu_recomp_*.cpp"}, QDir::Files, QDir::Name);
    for (const auto &chunk : chunks) {
        const auto path = w.root + "/port/recompiled/" + chunk;
        const auto text = readText(path);
        for (const auto &profile : completions) {
            if (!text.contains("void func_" + profile.entry + "(ppu_context* ctx)\n{"))
                continue;
            const auto match = search(function(profile.entry), text);
            if (!match)
                continue;
            require(sha256(match->captured(0)) == profile.pin, "Completion body differs from the reviewed " + profile.version + " profile");
            candidates.push_back({&profile, path, text, *match});
        }
    }
    require(candidates.size() == 1, "Expected exactly one reviewed completion profile");
    const auto &[profile, path, original, match] = candidates.front();
    const auto reference = replace(match.captured(0), "func_" + profile->entry + "(", "buzz_completion_reference(", 1);
    const auto replacement = profile->marker + reference + R"(
#include "native_completion.h"
#include "native_slot_queue.h"
extern "C" int ps3_spurs_try_busy_native(uint32_t);
void BUZZ_COMPLETION_FN(ppu_context* ctx) {
    static const int mode = [] { const char* e = getenv("BUZZ_NATIVE_COMPLETION");
        int value = e ? atoi(e) : 0;
        fprintf(stderr, "[native-completion] mode=%d\n", value); return value; }();
    if (mode == 2 && buzz_native_completion_busy(ctx, ps3_spurs_try_busy_native)) return;
    if (mode) buzz_native_completion(ctx); else buzz_completion_reference(ctx);
}
)";
    auto output = original.left(match.capturedStart()) + replacement + original.mid(match.capturedEnd());
    const auto selector = search(function(profile->selector), output);
    require(selector && sha256(selector->captured(0)) == profile->selectorPin, "Slot selector differs from the reviewed " + profile->version + " profile");
    const auto anchor = "loc_" + profile->wait + ": ;\n";
    require(count(selector->captured(0), anchor) == 1 && selector->captured(0).contains("\nloc_" + profile->ready + ": ;\n"),
            "Ambiguous completion queue insertion");
    const auto queued = replace(selector->captured(0), anchor, anchor + "    if (buzz_wait_completed_slot(ctx)) { goto loc_" + profile->ready + "; }\n");
    output = output.left(selector->capturedStart()) + queued + output.mid(selector->capturedEnd());
    output = orderedJoin(output, profile->version);
    const auto name = QFileInfo(path).fileName();
    const auto dest = w.root + "/analysis/native-completion";
    writeText(dest + "/" + name, output);
    writeText(dest + "/reference.inc", reference);
    writeText(dest + "/profile.json",
              QString::fromUtf8(QJsonDocument(QJsonObject{{"version", profile->version}, {"source", name}}).toJson(QJsonDocument::Compact)));
    return dest + "/" + name;
}
} // namespace

PpuAdapters ppuAdapters(const Workspace &w, bool, bool) {
    PpuAdapters adapters;
    adapters.completion = completion(w);
    regionalKernels(w, adapters.completion, adapters);
    return adapters;
}
} // namespace prepare::opt

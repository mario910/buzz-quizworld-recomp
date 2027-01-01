#include "game_catalog.h"
#include "spu_lift.h"
#include <QDir>
#include <QRegularExpression>
#include <algorithm>
#include <iterator>

namespace prepare {
namespace {
QString hex(quint64 value, int width) {
    return QString::number(value, 16).toUpper().rightJustified(width, '0');
}
QString localIncludes(const QByteArray &source) {
    static const QRegularExpression include(R"rx(#include\s+"(?:\.\./)+runtime/spu/([A-Za-z0-9_]+\.h)")rx");
    return QString::fromUtf8(source).replace(include, "#include \"\\1\"");
}

struct DiscRole {
    int euOffset, usOffset;
    const char *name;
    int id;
};
struct DiscEntry {
    int offset, address;
    quint32 word;
};
struct UpdateJob {
    int offset, size, codeEnd;
    quint64 fingerprint;
    const char *name;
    int id;
};
struct UpdateEntry {
    int id, address;
};
#include "spu_raw_profiles.inc"

// Indirect targets observed on the fingerprinted BCES00305 executable.
constexpr DiscEntry tvEntries[] = {
    {0x623B80, 0x0CA8, 0x40800089},
    {0x623B80, 0x0D88, 0x408000AC},
    {0x623B80, 0x1600, 0x40A0002A},
    {0x623B80, 0x1770, 0x1C072D56},
    {0x623B80, 0x19A0, 0x40BFFFCB},
    {0x623B80, 0x1B60, 0x4080009E},
    {0x623B80, 0x1CEC, 0x408000CC},
    {0x62B100, 0x12B8, 0x40800089},
    {0x62B100, 0x1398, 0x408000AC},
    {0x62B100, 0x1C10, 0x40A0002A},
    {0x62B100, 0x1D80, 0x1C072D56},
    {0x62B100, 0x1FB0, 0x40BFFFCB},
    {0x62B100, 0x2170, 0x4080009E},
    {0x62B100, 0x22FC, 0x408000CC},
    {0x632E00, 0x0048, 0x7C200202},
    {0x632E00, 0x02C0, 0x1C004204},
    {0x632E00, 0x07E0, 0x1C004305},
    {0x632E00, 0x0F30, 0x04002903},
    {0x632E00, 0x0F48, 0x04002903},
    {0x632E00, 0x0F58, 0x41000218},
    {0x632E00, 0x193C, 0x0F6143A4},
    {0x632E00, 0x1E94, 0x3400069B},
    {0x632E00, 0x34E0, 0x3400018C},
    {0x632E00, 0x34EC, 0x3400288B},
    {0x632E00, 0x3630, 0x4080100A},
    {0x632E00, 0xCB48, 0x04000C08},
    {0x632E00, 0xCBC0, 0xE107AA8D},
    {0x632E00, 0xD8F8, 0x54A0023F},
    {0x65D880, 0x0048, 0x7C200202},
    {0x65D880, 0x02C0, 0x1C004204},
    {0x65D880, 0x07E0, 0x1C004305},
    {0x65D880, 0x1298, 0x04002A03},
    {0x65D880, 0x12B0, 0x04002A03},
    {0x65D880, 0x12C0, 0x41000208},
    {0x65D880, 0x1DBC, 0x0F6143A4},
    {0x65D880, 0x2314, 0x3400069B},
    {0x65D880, 0x3960, 0x3400018C},
    {0x65D880, 0x396C, 0x3400288B},
    {0x65D880, 0x3AB0, 0x4080100A},
    {0x66C080, 0x1240, 0x40800089},
    {0x66C080, 0x1320, 0x408000AC},
    {0x66C080, 0x1B98, 0x40A0002A},
    {0x66C080, 0x1D08, 0x1C072D56},
    {0x66C080, 0x1F38, 0x40BFFFCB},
    {0x66C080, 0x20F8, 0x4080009E},
    {0x66C080, 0x2284, 0x408000CC},
};

struct RawJob {
    QByteArray bytes;
    QString name;
    int id, offset, codeEnd;
    QSet<int> extra;
    QVector<int> probeSizes;
};

QVector<RawJob> discJobs(const QByteArray &elf, bool us, const Cancel &cancel, bool tv,
                         const QString &adapter) {
    const bool music = adapter == "music";
    const bool brain = adapter == "brain";
    const auto embedded = findSpuImages(elf, cancel);
    QVector<int> starts, boundaries{int(elf.size())};
    for (const auto &image : embedded)
        boundaries.append(int(image.offset));
    const int limit = music ? 0x9e5080 : 0x850000;
    for (int offset = music ? 0x93cb80 : tv ? 0x600000 : 0x700000;
         offset < std::min(qsizetype(limit), elf.size() - 16); offset += 128) {
        if (offset % 4096 == 0)
            cancelled(cancel);
        if (std::any_of(embedded.cbegin(), embedded.cend(), [=](const SpuImage &image) {
                return quint64(offset) >= image.offset && quint64(offset) - image.offset < image.size;
            }))
            continue;
        bool signature = true;
        for (int word = 0; word < 16; word += 4)
            signature &= (be32(elf, offset + word) & 0xFE00007F) == 0x42000002;
        if (signature)
            starts.append(offset);
    }
    // These IDs belong only to the probe. Do not select Quiz World native
    // replacements by image number, even when both games use the same ID.
    constexpr DiscRole tvRoles[] = {
        {0x623B80, 0, "tv_job_32", 32}, {0x62B100, 0, "tv_job_33", 33},
        {0x632E00, 0, "tv_job_34", 34}, {0x641980, 0, "tv_job_35", 35},
        {0x652B80, 0, "tv_job_36", 36}, {0x653F00, 0, "tv_job_37", 37},
        {0x65D080, 0, "tv_signal", 38}, {0x65D880, 0, "tv_job_39", 39},
        {0x66C080, 0, "tv_job_40", 40}, {0x673C80, 0, "tv_job_41", 41},
        {0x685800, 0, "tv_job_42", 42}, {0x693E80, 0, "tv_job_43", 43},
        {0x696C80, 0, "tv_job_44", 44}
    };
    const auto roles = tv ? tvRoles : discRoles;
    // Both Brain editions share the same job bytes. Use image IDs for
    // Brain and Music because their ELF offsets differ from Quiz TV.
    constexpr DiscEntry musicEntries[] = {
        {32, 0x1E34, 0x4080008D},
        {32, 0x1F48, 0x408000AA},
        {32, 0x2AF4, 0x40A00035},
        {32, 0x2C54, 0x408000BC},
        {32, 0x2E98, 0x40BFFF85},
        {32, 0x3198, 0x4080008C},
        {32, 0x330C, 0x40800088},
        {32, 0x37B8, 0x40A00028},
        {37, 0x0D50, 0x40802010},
        {37, 0x0EB0, 0x40800434},
        {37, 0x0F20, 0x40800088},
        {37, 0x1284, 0x40800429},
        {37, 0x3760, 0x426C6804},
        {37, 0x3948, 0x34000193},
        {37, 0x3D60, 0x1403EAB6},
        {37, 0x3F64, 0x5C03C528},
        {37, 0x4508, 0x42780030},
    };
    constexpr DiscEntry brainEntries[] = {
        {32, 0x0C90, 0x40800089},
        {32, 0x0D70, 0x408000AA},
        {32, 0x15A0, 0x40A0002A},
        {32, 0x1710, 0x1C072D56},
        {32, 0x1940, 0x40BFFFC5},
        {32, 0x1B00, 0x40800097},
        {32, 0x1C8C, 0x408000C1},
        {33, 0x12A0, 0x40800089},
        {33, 0x1380, 0x408000AA},
        {33, 0x1BB0, 0x40A0002A},
        {33, 0x1D20, 0x1C072D56},
        {33, 0x1F50, 0x40BFFFC5},
        {33, 0x2110, 0x40800097},
        {33, 0x229C, 0x408000C1},
        {34, 0x0048, 0x7C200202},
        {34, 0x02C0, 0x1C004204},
        {34, 0x0EB0, 0x04002903},
        {34, 0x0EC8, 0x04002903},
        {34, 0x0ED8, 0x41000218},
        {34, 0x18A0, 0x0F6143A4},
        {34, 0x1DD0, 0x34000692},
        {34, 0x342C, 0x3400018C},
        {34, 0x3438, 0x40A0000E},
        {34, 0x3564, 0x40A00010},
        {34, 0xC56C, 0x127F951B},
        {34, 0xC5E4, 0x2400E2CC},
        {39, 0x0048, 0x7C200202},
        {39, 0x02C0, 0x1C004204},
        {39, 0x1238, 0x04002A03},
        {39, 0x1250, 0x04002A03},
        {39, 0x1260, 0x4100023B},
        {39, 0x1D40, 0x0F6143A4},
        {39, 0x2270, 0x34000692},
        {39, 0x38CC, 0x3400018C},
        {39, 0x38D8, 0x40A0000E},
        {39, 0x3A04, 0x40A00010},
        {40, 0x11F0, 0x40800089},
        {40, 0x12D0, 0x408000AA},
        {40, 0x1B00, 0x40A0002A},
        {40, 0x1C70, 0x1C072D56},
        {40, 0x1EA0, 0x40BFFFC5},
        {40, 0x2060, 0x40800097},
        {40, 0x21EC, 0x408000C1},
    };
    require(starts.size() == qsizetype(tv ? std::size(tvRoles) : std::size(discRoles)), "Unexpected disc raw job count.");
    boundaries += starts;
    std::sort(boundaries.begin(), boundaries.end());
    QVector<RawJob> jobs;
    auto registrations = embedded.size();
    for (int i = 0; i < starts.size(); ++i) {
        const auto &role = roles[i];
        const int offset = (brain || music) ? starts[i] : us ? role.usOffset : role.euOffset;
        require(starts.contains(offset), "Unexpected disc raw job layout.");
        const int span = *std::upper_bound(boundaries.cbegin(), boundaries.cend(), offset) - offset;
        require(span <= 0x40000 && span % 4 == 0, "Invalid raw job extent.");
        RawJob job{part(elf, offset, span), QString::fromLatin1(role.name), role.id, offset, 0, {}, {}};
        int lastReturn = span - 4;
        while (lastReturn >= 16 && be32(job.bytes, lastReturn) != 0x35000000)
            lastReturn -= 4;
        require(lastReturn >= 16, "No return boundary in " + job.name);
        job.codeEnd = std::min(span, (lastReturn + 0x100 + 15) & ~15);
        // Geometry ends with a backwards branch and a hint beyond
        // the last ordinary return. Stop at the first padding word.
        if (brain && job.id == 36) {
            // The generic return + padding bound cuts through a tail at
            // 0xBB8 after just a nop and branch hint. Let the interpreter
            // run the whole tail, including its completion notification.
            require(job.codeEnd == 0xBC0 && be32(job.bytes, 0xBB8) == 0x4020007F &&
                    be32(job.bytes, 0xBBC) == 0x127FDE09, "Unexpected Brain job 36 tail");
            job.codeEnd = 0xBB8;
        } else if (brain && job.id == 34) {
            require(span >= 0xD59C && be32(job.bytes, 0xD590) == 0x327EF700 &&
                    be32(job.bytes, 0xD594) == 0x00200000 && be32(job.bytes, 0xD598) == 0,
                    "Unexpected Brain geometry boundary");
            job.codeEnd = 0xD598;
        } else if (tv && !music && job.id == 34) {
            require(span >= 0xDB6C && be32(job.bytes, 0xDB60) == 0x327EF700 &&
                        be32(job.bytes, 0xDB64) == 0x00200000 && be32(job.bytes, 0xDB68) == 0,
                    "Unexpected code boundary in " + job.name);
            job.codeEnd = 0xDB68;
        }
        for (int size = span; size >= span - 224 && size > lastReturn; size -= 16)
            job.probeSizes.append(size);
        registrations += job.probeSizes.size();
        // Quiz TV has its own indirect dispatch tables. Quiz World shares
        // the program bytes across discs, with different container offsets.
        const auto addEntries = [&](const auto &entries) {
            for (const auto &extra : entries) {
                if (extra.offset != ((brain || music) ? job.id : role.euOffset))
                    continue;
                require(extra.address < job.codeEnd && be32(job.bytes, extra.address) == extra.word,
                        "Reviewed raw job entry changed in " + job.name);
                job.extra.insert(extra.address);
            }
        };
        if (brain)
            addEntries(brainEntries);
        else if (music)
            addEntries(musicEntries);
        else if (adapter == "quiztv-100")
            addEntries(tvEntries);
        else if (!tv)
            addEntries(euEntries);
        jobs.append(std::move(job));
    }
    require(registrations <= 256, "Workload registration budget exceeded.");
    return jobs;
}

QVector<RawJob> updateRawJobs(const QByteArray &elf) {
    constexpr int signalSize = 2224;
    const ElfImage image(elf);
    auto signal = image.virtualBytes(0x7E9F80, signalSize);
    require(signal.size() == signalSize, "Unmapped raw signal job.");
    QVector<RawJob> jobs{{std::move(signal), "buzz_signal", 32, -1, 0x8A0, {}, {signalSize}}};
    for (const auto &entry : updateJobs) {
        auto bytes = part(elf, entry.offset, entry.size);
        const auto name = QString::fromLatin1(entry.name);
        require(spuFingerprint(bytes) == entry.fingerprint, "Unexpected raw job contents: " + name);
        RawJob job{std::move(bytes), name, entry.id, entry.offset, entry.codeEnd, {}, {entry.size}};
        for (const auto &extra : updateEntries) {
            if (extra.id == entry.id)
                job.extra.insert(extra.address);
        }
        jobs.append(std::move(job));
    }
    return jobs;
}
} // namespace

QJsonArray liftSpuWorkloads(const QString &images, const QString &output, const QString &title,
                            const Cancel &cancel) {
    require(!title.contains('\n') && !title.contains('\r') && !title.contains("*/"),
            "Invalid SPU registry title.");
    const QDir inputs(images), destination(output);
    const auto files = inputs.entryList({"*.elf"}, QDir::Files, QDir::Name | QDir::IgnoreCase);
    require(!files.isEmpty(), "No SPU ELF files found.");
    QSet<QString> prefixes;
    QStringList declarations, registrations;
    QJsonArray reports;
    for (const auto &file : files) {
        cancelled(cancel);
        const auto data = readFile(inputs.filePath(file));
        const auto image = validateSpuImage(data);
        const auto name = file.chopped(4);
        require(QRegularExpression("^[A-Za-z0-9_]+$").match(name).hasMatch(),
                "Invalid SPU workload name: " + file);
        const QString prefix = (name.front().isDigit() ? "img_" : "") + name + "_";
        require(!prefixes.contains(prefix), "Duplicate SPU symbol prefix: " + prefix);
        prefixes.insert(prefix);
        SpuLiftOptions options;
        options.prefix = prefix;
        const auto code = decodeSpuText(data, cancel);
        const auto bounds = findSpuBounds(data, code, cancel);
        const auto generated = liftSpu(code, bounds, options, cancel);
        const auto entry = prefix + "spu_func_" + hex(image.entry, 8);
        require(generated.source.contains(("void " + entry + "(spu_context* ctx) {").toUtf8()),
                "Missing generated SPU workload entry: " + entry);
        atomicWrite(output, destination.filePath(name + "/spu_recomp.h"),
                    localIncludes(generated.header).toUtf8(), cancel);
        atomicWrite(output, destination.filePath(name + "/spu_recomp.c"),
                    localIncludes(generated.source).toUtf8(), cancel);
        declarations.append("extern void " + entry + "(spu_context*);");
        declarations.append("extern void " + prefix + "spu_recomp_register(void);");
        const auto id = QString::number(reports.size() + 1);
        registrations.append("    spu_begin_image(" + id + "); " + prefix + "spu_recomp_register();");
        const auto registerImage = [&](quint64 fingerprint, const QString &label) {
            registrations.append("    spu_workload_register_img(0x" + hex(fingerprint, 16) + "ULL, " + entry +
                                 ", " + id + ", \"" + label + "\");");
        };
        registerImage(spuFingerprint(part(data, 0, image.size)), name);
        for (const auto &segment : image.loads) {
            if (segment.flags & 1) {
                const auto fingerprint = spuFingerprint(part(data, segment.offset, segment.fileSize));
                if (fingerprint)
                    registerImage(fingerprint, name + ".text");
                break;
            }
        }
        auto report = generated.report;
        report["image"] = name;
        reports.append(report);
    }
    QStringList registry{"/* spu_workloads.c -- GENERATED by BuzzPrepare.",
                         " * Registers the lifted SPU images of \"" + title +
                             "\" with the workload dispatch registry. */",
                         "#include \"spu_workload.h\"",
                         "",
                         "extern void spu_begin_image(int image_id);",
                         ""};
    registry.append(declarations);
    registry.append({"", "void spu_register_all(void)", "{"});
    registry.append(registrations);
    registry.append({"    spu_begin_image(0);", "}", "",
                     "__attribute__((constructor)) static void spu_register_all_ctor(void)", "{",
                     "    spu_register_all();", "}", ""});
    atomicWrite(output, destination.filePath("spu_workloads.c"), registry.join('\n').toUtf8(), cancel);
    return reports;
}
QJsonArray liftSpuRawJobs(const QByteArray &elf, const QString &titleId, const QString &output,
                          const Cancel &cancel) {
    const auto digest = QCryptographicHash::hash(elf, QCryptographicHash::Sha256).toHex();
    const bool tv = matchesDesktopProfile(titleId, digest);
    const auto profile = tv ? QStringLiteral("quiztv-probe") : identify(titleId, QString::fromLatin1(digest));
    const auto jobs = profile == "quizworld-102-verified"
                          ? updateRawJobs(elf)
                          : discJobs(elf, profile == "quizworld-us100", cancel, tv,
                                     desktopProfile(titleId, digest)["adapter"].toString());
    const QDir destination(output);
    QStringList declarations, registrations;
    QJsonArray reports;
    for (const auto &job : jobs) {
        cancelled(cancel);
        QVector<SpuInstruction> instructions;
        instructions.reserve(job.bytes.size() / 4);
        // Return classification uses the entire payload, even past the lifted code.
        for (int address = 0; address + 4 <= job.bytes.size(); address += 4) {
            if (address % 4096 == 0)
                cancelled(cancel);
            instructions.append(decodeSpu(be32(job.bytes, address), address));
        }
        const auto bounds = findRawSpuBounds(instructions.first(job.codeEnd / 4), 0x10, job.extra, cancel);
        if (tv) {
            for (int pc : job.extra)
                require(std::any_of(bounds.cbegin(), bounds.cend(), [pc](const SpuBound &b) { return b.start == pc; }),
                        "Missing Quiz TV dispatch target in " + job.name);
        }
        SpuLiftOptions options;
        options.prefix = job.name + "_";
        if (profile == "quizworld-102-verified" && job.id == 34)
            options.interpreterResumes = job.extra;
        const auto generated = liftSpu(instructions, bounds, options, cancel);
        atomicWrite(output, destination.filePath(job.name + "/spu_recomp.h"),
                    localIncludes(generated.header).toUtf8(), cancel);
        atomicWrite(output, destination.filePath(job.name + "/spu_recomp.c"),
                    localIncludes(generated.source).toUtf8(), cancel);
        const QString entry = options.prefix + "spu_func_00000010";
        declarations.append("extern void " + entry + "(spu_context*);");
        declarations.append("extern void " + options.prefix + "spu_recomp_register(void);");
        const auto id = QString::number(job.id);
        registrations.append("    spu_begin_image(" + id + "); " + options.prefix + "spu_recomp_register();");
        QJsonArray sizes;
        for (int size : job.probeSizes) {
            const auto fingerprint = spuFingerprint(part(job.bytes, 0, size));
            registrations.append("    spu_workload_register_img(0x" + hex(fingerprint, 16) + "ULL, " + entry +
                                 ", " + id + ", \"" + job.name + "\");");
            sizes.append(size);
        }
        reports.append(QJsonObject{{"name", job.name},
                                   {"image_id", job.id},
                                   {"offset", job.offset},
                                   {"span", job.bytes.size()},
                                   {"code_end", job.codeEnd},
                                   {"probe_sizes", sizes}});
    }
    QStringList registry{"/* Generated by BuzzPrepare. */", "#include \"spu_workload.h\"",
                         "extern void spu_begin_image(int);"};
    registry.append(declarations);
    registry.append({"__attribute__((constructor)) static void buzz_raw_jobs_register(void)", "{"});
    registry.append(registrations);
    registry.append({"    spu_begin_image(0);", "}", ""});
    atomicWrite(output, destination.filePath("jobmods_register.c"), registry.join('\n').toUtf8(), cancel);
    return reports;
}
QJsonArray liftMultiStream(const QByteArray &elf, const QString &titleId, const QString &firmware,
                           const QString &output, const Cancel &cancel) {
    const auto digest = QCryptographicHash::hash(elf, QCryptographicHash::Sha256).toHex();
    const auto desktop = desktopProfile(titleId, digest);
    require(desktop.isEmpty() || desktop["adapter"] == "quiztv-100",
            "No reviewed MultiStream adapter for this executable.");
    const bool tv = !desktop.isEmpty();
    const auto profile = tv ? QStringLiteral("quiztv-probe") : identify(titleId, QString::fromLatin1(digest));
    const bool update = profile == "quizworld-102-verified";
    const bool us = profile == "quizworld-us100";
    struct Module {
        const char *name;
        quint32 offset;
        const char *digest;
        int base;
        QVector<int> entries;
        int skipLo = 0, skipHi = 0;
    };
    // Quiz TV loaded these entry points at runtime. The SDK also checks
    // resident code before dispatching and retains its interpreter fallback.
    const Module tvModules[] = {
        {"atrac", 0, "c543ecc87e82beec3159d88fbb73dc4229424d357c0a48be3c4cb55d3fdefadc",
         0x32E10, {0x370D8}, 0x53C0, 0x53D0},
        {"compressor", 0x6A5B00, "bee9b82ad3db90cc0611981b0535acb7cdcd6a7ac2452bbf3b37aaabec45f778",
         0x2F910, {0x2FFF0}},
        {"vumeter", 0x6A8C80, "8db5194ffb7bfcb46ed9727e7d6aa84dd4f386bd4e86cc16d9eec6060ab0d6e7",
         0x2F510, {0x2F570}},
    };
    const Module modules[] = {
        {"atrac",
         0,
         "c543ecc87e82beec3159d88fbb73dc4229424d357c0a48be3c4cb55d3fdefadc",
         update ? 0x32B10 : 0x32890,
         {update ? 0x36DD8 : 0x36B58},
         0x53C0,
         0x53D0},
        {"compressor",
         update ? 0x71F480u : (us ? 0x736300u : 0x737100u),
         update ? "7afc1a08a0536176a9a6a7f2ff0749c5581dec1f18caf2aaae7640d5a382c0d7"
                : "64fa006a8073a801d87fd816926189a15cbac8ffb8d67cf5fe78adce1e711f05",
         update ? 0x2FE10 : 0x2FB90,
         {update ? 0x304F0 : 0x30278}},
        {"vumeter", update ? 0x722680u : (us ? 0x739380u : 0x73A180u),
         update ? "e6cd56546fe5ff596e009077fd028f9b5e71ce1d1046832f9f578dbeef205d1a"
                : "c3a67640bca66ef439648e609637d52b3bfe830f6c0182207cc97440c89b89c0",
         update ? 0x2FA10 : 0x2F7F0, update ? QVector<int>{0x2FA70} : QVector<int>{}},
    };
    const QDir destination(output);
    QStringList registry{
        "/* GENERATED by BuzzPrepare: runtime-loaded MultiStream code. */", "#include <stdint.h>",
        "extern void spu_begin_image(int image_id);",
        "extern void spu_runtime_code_register(uint32_t lsa, uint32_t size, uint32_t skip_lo,",
        "                                      uint32_t skip_hi, uint64_t fnv, int image_id);"};
    QStringList calls;
    QJsonArray reports;
    for (size_t i = 0; i < (tv ? std::size(tvModules) : std::size(modules)); ++i) {
        const auto &module = tv ? tvModules[i] : modules[i];
        cancelled(cancel);
        const auto name = QString::fromLatin1(module.name);
        QByteArray text;
        if (module.offset) {
            const auto image = validateSpuImage(elf, module.offset);
            text = elfText(part(elf, module.offset, image.size));
        } else {
            text = elfText(readFile(QDir(firmware).filePath("sys/external/flashATRAC.pic")));
        }
        require(QCryptographicHash::hash(text, QCryptographicHash::Sha256).toHex() == module.digest,
                "Unreviewed MultiStream module: " + name);
        require(!text.isEmpty() && text.size() % 4 == 0 && module.base + text.size() <= 0x40000 &&
                    module.skipHi <= text.size(),
                "Invalid MultiStream module extent: " + name);
        QVector<SpuInstruction> code;
        for (int offset = 0; offset < text.size(); offset += 4) {
            if (offset % 4096 == 0)
                cancelled(cancel);
            code.append(decodeSpu(be32(text, offset), module.base + offset));
        }
        const auto bounds = findSpuModuleBounds(text, code, module.entries, cancel);
        SpuLiftOptions options;
        options.prefix = "buzz_mstream_" + name + "_";
        const auto generated = liftSpu(code, bounds, options, cancel);
        require(!generated.source.contains("spu_unsupported"), "Unsupported MultiStream code: " + name);
        atomicWrite(output, destination.filePath(name + "/spu_recomp.h"), generated.header, cancel);
        atomicWrite(output, destination.filePath(name + "/spu_recomp.c"), generated.source, cancel);

        // Runtime-loaded code uses standard FNV-1a, unlike the image registry.
        quint64 fingerprint = 0xCBF29CE484222325ULL;
        for (qsizetype offset = 0; offset < text.size(); ++offset) {
            if (offset < module.skipLo || offset >= module.skipHi)
                fingerprint = (fingerprint ^ quint8(text.at(offset))) * 0x100000001B3ULL;
        }
        const auto id = QString::number(50 + reports.size());
        const auto registrar = options.prefix + "spu_recomp_register();";
        registry.append("extern void " + options.prefix + "spu_recomp_register(void);");
        calls.append("    spu_begin_image(" + id + "); " + registrar);
        calls.append("    spu_runtime_code_register(0x" + hex(module.base, 5) + "u, 0x" +
                     hex(text.size(), 0) + "u, 0x" + hex(module.skipLo, 0) + "u, 0x" + hex(module.skipHi, 0) +
                     "u, 0x" + hex(fingerprint, 16) + "ull, " + id + ");");
        reports.append(QJsonObject{{"name", name},
                                   {"base", module.base},
                                   {"size", text.size()},
                                   {"fingerprint", hex(fingerprint, 16)}});
    }
    registry.append({"", "static void buzz_mstream_register(void)", "{"});
    registry.append(calls);
    registry.append(
        {"    spu_begin_image(0);", "}",
         "/* Before the game starts MultiStream (as spu_workloads.c registers images). */",
         "__attribute__((constructor)) static void buzz_mstream_init(void) { buzz_mstream_register(); }",
         ""});
    atomicWrite(output, destination.filePath("mstream_register.c"), registry.join('\n').toUtf8(), cancel);
    return reports;
}
} // namespace prepare

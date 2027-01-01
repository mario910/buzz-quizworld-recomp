#include "disc.h"
#include "disc_catalog.h"
#include "elf.h"
#include "game_build.h"
#include "game_catalog.h"
#include "import.h"
#include "ppu_scalar.h"
#include "ppu_emit.h"
#include "ppu_vector.h"
#include "session.h"
#include "spu_decode.h"
#include "spu_images.h"
#include "spu_lift.h"
#include "upscaler.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

using namespace prepare;
class ImportTest final : public QObject {
    Q_OBJECT
    QString fixture(const QString &name) const {
        return QTest::qFindTestData("fixtures/" + name, __FILE__, __LINE__);
    }
    KeyStore keys() const { return KeyStore::fromFile(fixture("test-keys.json")); }
    void write(const QString &path, const QByteArray &bytes) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
    }
  private slots:
    void upscalerRejectsUnverifiedArchiveAndKeepsPreviousInstall() {
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        const QDir textures(runtime.filePath("textures"));
        QVERIFY(textures.mkpath(".upscaler-previous"));
        write(textures.filePath(".upscaler-previous/installed"), "previous install");
        const auto archive = runtime.filePath("unverified.zip");
        {
            QFile file(archive);
            QVERIFY(file.open(QIODevice::WriteOnly));
#ifdef Q_OS_WIN
            QVERIFY(file.resize(45474481));
#else
            QVERIFY(file.resize(46931474));
#endif
        }
        QVERIFY_EXCEPTION_THROWN(installUpscaler(runtime.path(), {}, archive), std::runtime_error);
        QCOMPARE(readFile(textures.filePath("upscaler/installed")), "previous install");
        QCOMPARE(textures.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{"upscaler"});
    }
    void desktopCodegenRejectsUnreviewedLiftsBeforeReplacingOutput() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("lift.c"), output = dir.filePath("native.c");
        write(source, "/* changed SDK output */");
        write(output, "previous build");
        for (const auto &adapter : {QString("--brain"), QString("--music")}) {
          for (const int job : {32, 34, 36, 37, 39, 40, 42}) {
            const QStringList args{"lower", source, output, QString::number(job), adapter};
            try {
                quizTvCodegen(args);
                QFAIL("unexpected desktop image accepted");
            } catch (const std::runtime_error &error) {
                QVERIFY(QString::fromUtf8(error.what()).contains(adapter == "--music" ?
                    "Unrecognized Music job" : "Unrecognized Brain job"));
            }
            QCOMPARE(readFile(output), "previous build");
          }
        }
    }
    void restoresInterruptedGameUpdateBeforeReadingTheInstalledBuild() {
        QTemporaryDir project;
        const QDir game(project.filePath("dist"));
        QVERIFY(game.mkpath("runtime"));
        QVERIFY(game.mkdir(".buzz-update-previous"));
#ifdef Q_OS_WIN
        const QString executable = "BuzzQuizWorldRecomp.exe";
#else
        const QString executable = "BuzzQuizWorldRecomp";
#endif
        const QDir previous(game.filePath(".buzz-update-previous"));
        write(previous.filePath("files.json"),
              QJsonDocument(QJsonArray{executable, "runtime-test.dll"}).toJson());
        write(previous.filePath(executable), "previous executable");
        write(game.filePath(executable), "interrupted executable");
        write(game.filePath("runtime-test.dll"), "added by interrupted update");
        write(game.filePath("runtime/pc-settings.ini"), "volume=42\n");
        // The fixture omits EBOOT.elf. Recovery happens before that validation.
        QVERIFY_EXCEPTION_THROWN(rebuildGame(project.path(), {}, {}, 1), std::runtime_error);
        QCOMPARE(readFile(game.filePath(executable)), QByteArray("previous executable"));
        QCOMPARE(readFile(game.filePath("runtime/pc-settings.ini")), QByteArray("volume=42\n"));
        QVERIFY(!game.exists("runtime-test.dll"));
        QVERIFY(!previous.exists());
    }
    void desktopProfiles() {
        const QString tv = "83c333d44a36f2c6fc7b3f3dcf56df2ce7899b39ea5b89170205e831f441bab9";
        QCOMPARE(gameForTitle("BCES00305"), QString("quiztv"));
        QCOMPARE(discFamily("BCES00305", tv), QString("quiztv-100"));
        QVERIFY(matchesDesktopProfile("BCES00305", tv.toLatin1()));
        QVERIFY(!matchesDesktopProfile("BCES00440", tv.toLatin1()));
        QVERIFY(gameForTitle("UNKNOWN").isEmpty());
        QVERIFY_EXCEPTION_THROWN(discFamily("BCES00440", tv), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(discFamily("BCES00305", QString(64, '0')), std::runtime_error);
        QVERIFY(updateLanguages("BCES00647").contains("POL"));
        QVERIFY(updateLanguages("BCES00305").isEmpty());
        QCOMPARE(gameForTitle("BCES00347"), QString("brainuk"));
        QCOMPARE(discFamily("BCES00347", "6f4d1f05cde3d8a6e7836b65c7103cff0ccc6a248ca0b877a7da3e3453585a19"), QString("brainuk-100"));
        QVERIFY(!matchesDesktopProfile("BCES00347", tv.toLatin1()));
        QCOMPARE(gameForTitle("BCES00367"), QString("lamiglowki"));
        QCOMPARE(discFamily("BCES00367", "321d6b72333a102a6bf92e5deb2659e107af50ac77f7abf476de7d68d4034b44"), QString("lamiglowki-100"));
        QVERIFY(!matchesDesktopProfile("BCES00367", tv.toLatin1()));
        QCOMPARE(gameForTitle("BCES00828"), QString("musicquiz"));
        QCOMPARE(discFamily("BCES00828", "a7f5051c3067db76eb60e9f1bd57b2a738074812073ecb03a39c1d257aebd4eb"), QString("musicquiz-100"));
        QVERIFY(!matchesDesktopProfile("BCES00828", tv.toLatin1()));
    }
    void regionalUpdateProfiles() {
        const QString update = "9303ccce9bc223ca6da2eb837256ef08be6f1f460dcc6d5191889de7a4eee241";
        for (const auto &title : {"BCES00440", "BCES00644", "BCES00645", "BCES00646", "BCES00647", "BCUS98209"})
            QCOMPARE(identify(title, update), QString("quizworld-102-verified"));
        QVERIFY_EXCEPTION_THROWN(identify("BCES00440", QString(64, '0')), std::runtime_error);
    }
    void ppuScalarPreservesTocAndRecordForms() {
        QCOMPARE(lowerPpuScalar(decodePpu(0xe8410028), 0x8759d8),
                 "ctx->gpr[2] = 0x008759D8ULL; /*TOCFIX ld r2,N(r1)*/");
        QCOMPARE(lowerPpuScalar(decodePpu(0xe8410028)), "ctx->gpr[2] = vm_read64(ctx->gpr[1] + 0x28);");
        const auto integer = lowerPpuScalar(decodePpu(0x7c642e15));
        QVERIFY(integer.contains("const uint64_t _a = ctx->gpr[4], _b = ctx->gpr[5]"));
        QVERIFY(integer.contains("_ov << 30"));
        QVERIFY(integer.indexOf("_ov << 30") < integer.indexOf("_c << 28"));
        QCOMPARE(lowerPpuScalar(decodePpu(0xfc22182b)),
                 "ctx->fpr[1] = ppu_fadd(ctx->fpr[2], ctx->fpr[3]); "
                 "ctx->cr = (ctx->cr & ~0x0F000000u) | ((ctx->fpscr >> 4) & 0x0F000000u);");
        QVERIFY(lowerPpuScalar(decodePpu(0x4e800020)).isEmpty());
    }
    void ppuVectorUsesEncodedRegisterOrderAndStatus() {
        const auto opcode = [](quint32 xo) { return decodePpu(0x10642800u | xo); };
        QCOMPARE(lowerPpuVector(opcode(0x1AE)),
                 "vmx_vmaddfp(&ctx->vr[3], &ctx->vr[4], &ctx->vr[5], &ctx->vr[6], ctx->vscr);");
        QCOMPARE(lowerPpuVector(opcode(0x406)),
                 "{ uint32_t _c6 = vmx_vcmpequb(&ctx->vr[3], &ctx->vr[4], &ctx->vr[5]); "
                 "ctx->cr = (ctx->cr & ~0xF0u) | (_c6 << 4); }");
        QCOMPARE(lowerPpuVector(opcode(0x30E)),
                 "vmx_vpkpx(&ctx->vr[3], &ctx->vr[4], &ctx->vr[5], &ctx->vscr);");
        QCOMPARE(lowerPpuVector(opcode(0x3CE)),
                 "vmx_vupkpx(&ctx->vr[3], &ctx->vr[5], 1);");
        QCOMPARE(lowerPpuVector(opcode(0x3CA)),
                 "vmx_vctsxs(&ctx->vr[3], &ctx->vr[5], 4, &ctx->vscr);");
        QCOMPARE(lowerPpuVector(decodePpu(0x7c6028ceu)),
                 "{ uint64_t ea = (ctx->gpr[5]) & ~0xFULL; vm_raw_ld16(&ctx->vr[3], ea); }");
        QVERIFY(lowerPpuVector(decodePpu(0x4e800020)).isEmpty());
        QVERIFY(lowerPpuVector(opcode(0x7FF)).isEmpty());
    }

    void spuLiftPreservesCallReturnAndStopSemantics() {
        const QVector<SpuInstruction> instructions{
            decodeSpu(0x33000184, 0), // brsl r4, 0xC
            decodeSpu(0x00000110, 4), // Resuming LV2 stop
            decodeSpu(0x35000000, 8), // bi r0
            decodeSpu(0x35000200, 12) // bi r4
        };
        SpuLiftOptions options;
        options.prefix = "probe";
        const auto lifted = liftSpu(instructions, {{0, 12}, {12, 16}}, options);
        QCOMPARE(lifted.report.value("call_targets").toArray(), QJsonArray{12});
        QVERIFY(lifted.source.contains("ctx->host_depth++; probe_spu_func_0000000C(ctx);"));
        QVERIFY(lifted.source.contains("spu_drain_call(ctx, 0x4);"));
        QVERIFY(lifted.source.contains("if (ctx->status != SPU_STATUS_RUNNING) return;"));
        QVERIFY(lifted.source.contains("SPU_RET_REG(ctx, 4);"));
        QVERIFY(lifted.source.contains("SPU_RET(ctx);"));
        options.interpreterResumes.insert(12);
        const auto resumed = liftSpu(instructions, {{0, 12}, {12, 16}}, options);
        QVERIFY(resumed.source.contains("{ 0x0000000Cu, probe_spu_func_0000000C_resume,"));
        QVERIFY(resumed.source.contains("_resume(spu_context* ctx) {\n    ctx->status = SPU_STATUS_RUNNING;"));
        QVERIFY(resumed.source.contains("ctx->host_depth++; probe_spu_func_0000000C(ctx);"));
        options.forceIndirect.insert(12);
        const auto forced = liftSpu(instructions, {{0, 12}, {12, 16}}, options);
        QVERIFY(forced.source.contains("ctx->pc = ctx->gpr[4]._u32[0];"));
    }

    void spuDecoderMatchesSdkAcrossEveryOpcodePrefix() {
        quint32 state = 0x51c0dec0;
        auto word = [&] {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return state;
        };
        auto hex = [](quint32 value) {
            return QByteArray::number(value, 16).toUpper().rightJustified(8, '0');
        };
        QCryptographicHash digest(QCryptographicHash::Sha256);
        for (quint32 op = 0; op < 2048; ++op)
            for (int i = 0; i < 8; ++i) {
                const auto raw = (op << 21) | (word() & 0x1fffff), address = word() & 0x3fffc;
                const auto decoded = decodeSpu(raw, address);
                digest.addData(hex(raw) + ':' + hex(address) + ':' + decoded.mnemonic.toUtf8() + ':' +
                               decoded.operands.toUtf8() + '\n');
            }
        QCOMPARE(digest.result().toHex(), readFile(fixture("spu-decode.sha256")).trimmed());
    }
    void extractsSpuImagesWithReferenceExtentsAndFingerprints() {
        QTemporaryDir temp;
        const auto bytes = readFile(fixture("spu-container.fixture"));
        const auto expected = QJsonDocument::fromJson(readFile(fixture("spu-images.json"))).array();
        const auto actual = extractSpuImages(bytes, temp.path());
        QCOMPARE(actual, expected);
        QCOMPARE(actual.size(), 2);
        for (const auto &entry : actual) {
            const auto object = entry.toObject();
            const auto file = temp.filePath(object["name"].toString());
            QCOMPARE(readFile(file), part(bytes, object["offset"].toInt(), object["size"].toInt()));
            QCOMPARE(fileHash(file), object["sha256"].toString());
        }
        QVERIFY_EXCEPTION_THROWN(findSpuImages(bytes, [] { fail("cancelled"); }), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(validateSpuImage(bytes, bytes.size() - 4), std::runtime_error);
    }
    void ppuLoaderMatchesReferenceWithOpdAndFirmwareImports() {
        const auto input = readFile(fixture("ppu-image.fixture"));
        const auto result = analyzePpu(ElfImage(input));
        const auto reference = QJsonDocument::fromJson(readFile(fixture("ppu-analysis.json"))).object();
        QCOMPARE(result.functions, reference["functions"].toArray());
        QCOMPARE(result.image, reference["image"].toArray());
        QCOMPARE(result.imports, reference["imports"].toArray());
        QCOMPARE(result.loader, reference["loader"].toObject());
        QCOMPARE(result.imports.size(), 2);
        QCOMPARE(result.functions.size(), 2);
        QVERIFY_EXCEPTION_THROWN(ElfImage(input.left(88)), std::runtime_error);
        auto invalid = input;
        qToBigEndian<quint64>(0xffffffffffffffffull, invalid.data() + 32);
        QVERIFY_EXCEPTION_THROWN(ElfImage{invalid}, std::runtime_error);
    }
    void nativePpuEmitsReachableBranchesFunctionsAndImports() {
        auto image = readFile(fixture("ppu-image.fixture"));
        qToBigEndian<quint16>(1, image.data() + 0x386);
        qToBigEndian<quint32>(0x10040, image.data() + 0x430);
        const quint32 instructions[]{
            0x7C0802A6, // mflr r0
            0x38600000, // li r3, 0
            0x38630001, // addi r3, r3, 1
            0x4200FFFC, // bdnz back to addi
            0x48000011, // bl 0x10020
            0x7C0803A6, // mtlr r0
            0x48000028, // b 0x10040, an HLE import
            0x00000000, // Unreachable padding
            0x48000005, // bl to the next instruction, to read the PC via LR
            0x41820008, // beq 0x1002c
            0x38630002, // addi r3, r3, 2
            0x4E800020, // blr
        };
        for (size_t i = 0; i < std::size(instructions); ++i)
            qToBigEndian(instructions[i], image.data() + 0x200 + i * 4);

        QTemporaryDir temp;
        const auto output = temp.filePath("lift");
        const auto report = emitPpuProgram(ElfImage(image), output);
        QCOMPARE(report["functions"].toInt(), 4);
        QCOMPARE(report["instructions"].toInt(), 11);
        QCOMPARE(report["unsupported"].toInt(), 0);
        QCOMPARE(report["unresolved"].toInt(), 0);
        const auto source = readFile(output + "/ppu_recomp_000.cpp");
        QVERIFY(source.contains("if ((--ctx->ctr != 0)) { goto loc_00010008; }"));
        QVERIFY(source.contains("ctx->lr = 0x00010014u; func_00010020(ctx); DRAIN_TRAMPOLINE(ctx);"));
        QVERIFY(source.contains("func_00010040(static_cast<ppu_context*>(p));"));
        QVERIFY(source.contains("ctx->lr = 0x00010024u;\n"));
        QVERIFY(source.contains("ps3_hle_call(0x12345678u, ctx);"));
        const auto table = readFile(output + "/ppu_function_table.cpp");
        QVERIFY(table.contains("function_table_count = 4;"));
        QVERIFY_EXCEPTION_THROWN(emitPpuProgram(ElfImage(image), output), std::runtime_error);

        const auto incomplete = temp.filePath("incomplete");
        qToBigEndian<quint32>(0, image.data() + 0x228); // Reachable invalid instruction
        QVERIFY_EXCEPTION_THROWN(emitPpuProgram(ElfImage(image), incomplete), std::runtime_error);
        QVERIFY(!QFileInfo::exists(incomplete));
        QVERIFY(emitPpuProgram(ElfImage(image), incomplete, true)["unsupported"].toInt() > 0);

        const quint32 computed[]{
            0x3CC00001, // lis r6, 1
            0x38C60014, // addi r6, r6, 0x14
            0x7CC63A14, // add r6, r6, r7
            0x7CC903A6, // mtctr r6
            0x4E800420, // bctr
            0x38630001, // addi r3, r3, 1
            0x38630001, // addi r3, r3, 1
            0x4E800020, // blr
            0x4E800020, // Second function
        };
        for (size_t i = 0; i < std::size(computed); ++i)
            qToBigEndian(computed[i], image.data() + 0x200 + i * 4);
        const auto computedOutput = temp.filePath("computed");
        QCOMPARE(emitPpuProgram(ElfImage(image), computedOutput)["unsupported"].toInt(), 0);
        const auto computedSource = readFile(computedOutput + "/ppu_recomp_000.cpp");
        QVERIFY(computedSource.contains("case 0x00010014u: goto loc_00010014;"));
        QVERIFY(computedSource.contains("case 0x0001001Cu: goto loc_0001001C;"));
    }
    void nativePpuUsesAbsoluteAndRelativeMemoryTables() {
        QTemporaryDir temp;
        for (int layout = 0; layout < 3; ++layout) {
            const bool relative = layout != 0;
            auto image = readFile(fixture("ppu-image.fixture"));
            qToBigEndian<quint16>(2, image.data() + 56); // Skip firmware import metadata.
            QVector<quint32> dispatch{0x8162FFC0, 0x78891788, 0x7C09582E}; // TOC, index * 4, lwzx
            if (relative)
                dispatch << 0x7C0007B4 << 0x7C005A14; // extsw, add table base
            if (layout == 2) {
                dispatch = {0x78891788, 0x8002FFC0, 0x7D290214, 0x80090000,
                            0x8122FFC0, 0x7C0007B4, 0x7C004A14}; // Reload the base into a different register.
            }
            dispatch << 0x7C0903A6 << 0x4E800420; // mtctr, bctr
            const auto base = quint32(0x10000 + dispatch.size() * 4);
            for (const auto target : {0x10040u, 0x10048u, 0x10040u, 0x10048u})
                dispatch.append(relative ? target - base : target);
            for (qsizetype i = 0; i < dispatch.size(); ++i)
                qToBigEndian(dispatch[i], image.data() + 0x200 + i * 4);
            qToBigEndian(base, image.data() + 0x440);
            qToBigEndian<quint32>(base + 4, image.data() + 0x308);
            qToBigEndian<quint32>(0x38600007, image.data() + 0x240);
            qToBigEndian<quint32>(0x4E800020, image.data() + 0x244);
            qToBigEndian<quint32>(0x38600008, image.data() + 0x248);
            qToBigEndian<quint32>(0x4E800020, image.data() + 0x24C);
            const auto output = temp.filePath(QString::number(layout));
            const auto report = emitPpuProgram(ElfImage(image), output);
            QCOMPARE(report["memory_jump_tables"].toInt(), 1);
            QCOMPARE(report["unsupported"].toInt(), 0);
            const auto source = readFile(output + "/ppu_recomp_000.cpp");
            QVERIFY(source.contains("case 0x00010040u:"));
            QVERIFY(source.contains("case 0x00010048u:"));
            const auto tableFunction = QByteArray::number(base + 4, 16).rightJustified(8, '0').toUpper();
            QVERIFY(!source.contains("void func_" + tableFunction + "(")); // Stray OPD seed inside table.
        }
    }
    void nativePpuResolvesDescriptorAndCodeCallsPastInitialBoundary() {
        auto image = readFile(fixture("ppu-image.fixture"));
        qToBigEndian<quint16>(2, image.data() + 56);
        qToBigEndian<quint32>(0x10040, image.data() + 0x308);
        qToBigEndian<quint32>(0x11188, image.data() + 0x30C);
        qToBigEndian<quint32>(0x48001009, image.data() + 0x200); // bl to OPD at 0x11008
        qToBigEndian<quint32>(0x4800004D, image.data() + 0x204); // bl to code at 0x10050
        qToBigEndian<quint32>(0x4E800020, image.data() + 0x208);
        qToBigEndian<quint32>(0x4E800020, image.data() + 0x240);
        qToBigEndian<quint32>(0x4E800020, image.data() + 0x250);
        QTemporaryDir temp;
        const auto output = temp.filePath("calls");
        const auto report = emitPpuProgram(ElfImage(image), output, false, {}, 0x10030);
        QCOMPARE(report["unresolved"].toInt(), 0);
        const auto source = readFile(output + "/ppu_recomp_000.cpp");
        QVERIFY(source.contains("ctx->gpr[2] = 0x00011188u; func_00010040(ctx);"));
        QVERIFY(source.contains("ctx->gpr[2] = savedToc;"));
        QVERIFY(source.contains("func_00010050(ctx);"));
    }
    void completeNativeEncryptedImportAndResumeAfterPublication() {
        QTemporaryDir temp;
        const auto game = temp.filePath("game");
        QVERIFY(QDir().mkpath(game + "/PS3_GAME/USRDIR"));
        write(game + "/PS3_GAME/PARAM.SFO", readFile(fixture("sfo.fixture")));
        write(game + "/PS3_GAME/USRDIR/EBOOT.BIN", "unselected disc");
        const auto firmware = temp.filePath("firmware.pup"), update = temp.filePath("update.bin");
        write(firmware, readFile(fixture("firmware.fixture")));
        write(update, readFile(fixture("update-certified.fixture")));
        Inputs inputs;
        inputs.game = game;
        inputs.firmware = firmware;
        inputs.keys = fixture("test-keys.json");
        inputs.update = update;
        const auto expected = readFile(fixture("npdrm-expected.fixture"));
        const auto digest =
            QString::fromLatin1(QCryptographicHash::hash(expected, QCryptographicHash::Sha256).toHex());
        ImportHooks hooks;
        hooks.firmware = [](const QString &path) {
            require(readFile(path + "/data/font/test.TTF") == "owned font fixture", "bad firmware");
        };
        hooks.profile = [&](const QString &title, const QString &actual) {
            require(title == "BCES00647" && actual == digest, "unrecognized ELF");
            return QString("owned fixture profile");
        };
        const auto session = temp.filePath("session");
        auto state = importSession(inputs, session, false, {}, {}, hooks);
        QCOMPARE(readFile(session + "/executable/EBOOT.elf"), expected);
        QCOMPARE(state["done"].toArray(), QJsonArray({"install game update", "prepare executable", "install firmware"}));
        QCOMPARE(importSession(inputs, session, true, {}, {}, hooks)["done"], state["done"]);
        auto previous = state;
        previous["done"] = QJsonArray({"install firmware", "install game update", "prepare executable"});
        write(session + "/state.json", QJsonDocument(previous).toJson());
        QCOMPARE(importSession(inputs, session, true, {}, {}, hooks)["done"], previous["done"]);
        // Simulate a process ending after the firmware directory was published
        // but before its completion was saved in the ledger.
        auto done = state["done"].toArray();
        done.removeLast();
        state["done"] = done;
        auto outputs = state["outputs"].toObject();
        outputs.remove("install firmware");
        state["outputs"] = outputs;
        write(session + "/state.json", QJsonDocument(state).toJson());
        const auto resumed = importSession(inputs, session, true, {}, {}, hooks);
        QCOMPARE(resumed["done"].toArray().size(), 3);
        QCOMPARE(readFile(session + "/executable/EBOOT.elf"), expected);
    }
    void rejectLinkedSourcesBeforeStartingSession() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto game = temp.filePath("game"), flash = temp.filePath("flash");
        QVERIFY(QDir().mkpath(game + "/PS3_GAME/USRDIR"));
        QVERIFY(QDir().mkpath(flash + "/sys/external"));
        auto link = [](const QString &from, const QString &to) {
#ifdef Q_OS_WIN
            return QProcess::execute("cmd.exe", {"/d", "/c", "mklink", "/J", QDir::toNativeSeparators(to),
                                                QDir::toNativeSeparators(from)}) == 0;
#else
            return QFile::link(from, to);
#endif
        };
        Inputs input;
        input.game = game;
        input.firmware = flash;
        input.keys = fixture("test-keys.json");
        const auto session = temp.filePath("output");
        auto rejected = [&] {
            try {
                importSession(input, session);
            } catch (const std::runtime_error &error) {
                return QByteArray(error.what()).contains("junction") && !QFileInfo::exists(session);
            }
            return false;
        };
        input.game = temp.filePath("linked disc");
        QVERIFY(link(game, input.game));
        QVERIFY(rejected());
        input.game = game;
        input.firmware = temp.filePath("linked flash");
        QVERIFY(link(flash, input.firmware));
        QVERIFY(rejected());
        input.firmware = flash;
        QVERIFY(link(flash, game + "/PS3_GAME/USRDIR/nested"));
        QVERIFY(rejected());
    }
    void nativeSessionResumesAndRejectsChangedInputsAndOutputs() {
        QTemporaryDir temp;
        const auto game = temp.filePath("game"), flash = temp.filePath("flash");
        QVERIFY(QDir().mkpath(game + "/PS3_GAME/USRDIR"));
        QVERIFY(QDir().mkpath(flash + "/sys/external"));
        write(game + "/PS3_GAME/PARAM.SFO", readFile(fixture("sfo.fixture")));
        write(game + "/PS3_GAME/USRDIR/EBOOT.BIN", readFile(fixture("npdrm.fixture")));
        write(flash + "/sys/external/flashATRAC.pic", "owned module");
        Inputs input;
        input.game = game;
        input.firmware = flash;
        input.keys = fixture("test-keys.json");
        const auto expected = readFile(fixture("npdrm-expected.fixture"));
        const auto expectedHash =
            QString::fromLatin1(QCryptographicHash::hash(expected, QCryptographicHash::Sha256).toHex());
        ImportHooks hooks;
        hooks.firmware = [](const QString &) {};
        hooks.profile = [&](const QString &title, const QString &digest) {
            require(title == "BCES00647" && digest == expectedHash, "unsupported executable");
            return QString("owned test profile");
        };
        const auto session = temp.filePath("session");
        const auto state = importSession(input, session, false, {}, {}, hooks);
        QVERIFY(state["import_complete"].toBool());
        QCOMPARE(readFile(session + "/executable/EBOOT.elf"), expected);
        QCOMPARE(importSession(input, session, true, {}, {}, hooks)["done"], state["done"]);
        QVERIFY_EXCEPTION_THROWN(importSession(input, session, false, {}, {}, hooks), std::runtime_error);
        write(session + "/executable/EBOOT.elf", "changed");
        QVERIFY_EXCEPTION_THROWN(importSession(input, session, true, {}, {}, hooks), std::runtime_error);
        QCOMPARE(readFile(session + "/executable/EBOOT.elf"), QByteArray("changed"));
        const auto another = temp.filePath("another");
        importSession(input, another, false, {}, {}, hooks);
        write(game + "/PS3_GAME/USRDIR/EBOOT.BIN", "changed source");
        QVERIFY_EXCEPTION_THROWN(importSession(input, another, true, {}, {}, hooks), std::runtime_error);
        QVERIFY(!QFileInfo::exists(temp.filePath("last-ready.json")));
    }
    void nativeSessionRejectsUnrecognizedUpdateBeforeFirmware() {
        QTemporaryDir temp;
        const auto game = temp.filePath("game");
        QVERIFY(QDir().mkpath(game + "/PS3_GAME/USRDIR"));
        write(game + "/PS3_GAME/PARAM.SFO", readFile(fixture("sfo.fixture")));
        write(game + "/PS3_GAME/USRDIR/EBOOT.BIN", "unselected disc");
        const auto firmware = temp.filePath("firmware.pup"), update = temp.filePath("update.pkg");
        write(firmware, readFile(fixture("firmware.fixture")));
        write(update, readFile(fixture("update-0.fixture")));
        Inputs input;
        input.game = game;
        input.firmware = firmware;
        input.keys = fixture("test-keys.json");
        input.update = update;
        ImportHooks hooks;
        hooks.firmware = [](const QString &) {};
        const auto session = temp.filePath("session");
        QVERIFY_EXCEPTION_THROWN(importSession(input, session, false, {}, {}, hooks), std::runtime_error);
        QVERIFY(!QFileInfo::exists(session + "/import/dev_flash"));
        QVERIFY(!QFileInfo::exists(session + "/executable/EBOOT.elf"));
        QVERIFY(QFileInfo::exists(session + "/state.json"));
        QVERIFY_EXCEPTION_THROWN(importSession(input, session, true, {}, {}, hooks), std::runtime_error);
    }
    void readsAndExtractsIsoBridgeAndJoliet() {
        QTemporaryDir temp;
        for (bool udf : {false, true})
            for (bool joliet : {false, true}) {
                const auto name = QString("iso-%1-%2").arg(int(udf)).arg(int(joliet));
                DiscImage image(fixture(name + ".fixture"));
                const auto plan = image.inspect();
                QCOMPARE(plan.title, QString("BCES00647"));
                QCOMPARE(plan.files.size(), 2);
                QCOMPARE(plan.format, joliet ? QString("Joliet") : QString("ISO9660"));
                const auto output = temp.filePath(name);
                image.extract(plan, output);
                QCOMPARE(readFile(output + "/PS3_GAME/PARAM.SFO"), readFile(fixture("sfo.fixture")));
                QCOMPARE(readFile(output + "/PS3_GAME/USRDIR/EBOOT.BIN"), QByteArray("SCE\0synthetic", 13));
                QVERIFY_EXCEPTION_THROWN(image.extract(plan, output), std::runtime_error);
            }
        // The old negative fixture is a supported Polish Brain disc now.
        const auto brain = fixture("iso-wrong-title.fixture");
        QCOMPARE(DiscImage(brain).inspect().title, QString("BCES00367"));
        const auto unknown = temp.filePath("unsupported.iso");
        write(unknown, readFile(brain).replace("BCES00367", "XXXX99999"));
        QVERIFY_EXCEPTION_THROWN(DiscImage(unknown).inspect(), std::runtime_error);
        DiscImage image(fixture("iso-0-0.fixture"));
        QVERIFY_EXCEPTION_THROWN(image.inspect([] { fail("cancelled"); }), std::runtime_error);
        const auto plan = image.inspect();
        const auto cancelledOutput = temp.filePath("cancelled");
        QVERIFY_EXCEPTION_THROWN(image.extract(plan, cancelledOutput, {}, [] { fail("cancelled"); }),
                                 std::runtime_error);
        QVERIFY(!QFileInfo::exists(cancelledOutput));

        // Dumps that write the descriptor set terminator with version 0 (BCES00647 retail rip).
        auto bytes = readFile(fixture("iso-0-1.fixture"));
        qsizetype terminator = -1;
        for (qsizetype sector = 16; terminator < 0 && (sector + 1) * 2048 <= bytes.size(); ++sector)
            if (quint8(bytes[sector * 2048]) == 255)
                terminator = sector * 2048;
        QVERIFY(terminator > 0);
        bytes[terminator + 6] = 0;
        const auto versionZero = temp.filePath("terminator-version-0.iso");
        QFile out(versionZero);
        QVERIFY(out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size());
        out.close();
        QCOMPARE(DiscImage(versionZero).inspect().format, QString("Joliet"));
        bytes[terminator + 6] = 2;
        QVERIFY(out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size());
        out.close();
        QCOMPARE(DiscImage(versionZero).inspect().format, QString("Joliet"));
        bytes[16 * 2048 + 6] = 0;
        QVERIFY(out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size());
        out.close();
        QVERIFY_EXCEPTION_THROWN(DiscImage(versionZero).inspect(), std::runtime_error);
    }
    void catalogAcceptsOnlyThePinnedDiscKey() {
        const auto key = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f");
        const auto digest = QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex();
        const DiscCatalogEntry disc{1, "", "BCES00647", digest.constData()};
        const auto hex = key.toHex().toUpper();
        const auto wrong = QByteArray("BCES00644\t") + hex + "\r\n";
        const auto bad = QByteArray("BCES00647\t") + QByteArray(32, '0') + "\r\n";
        const auto valid = QByteArray("BCES00647\t") + hex + "\r\n";
        QCOMPARE(verifiedCatalogKey(wrong + bad + valid, disc), key);
        QVERIFY_EXCEPTION_THROWN(verifiedCatalogKey(wrong + bad, disc), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(verifiedCatalogKey(QByteArray(256 * 1024 + 1, ' '), disc), std::runtime_error);
        QVERIFY(discCatalogEntry(32) == nullptr);
        QVERIFY(discCatalogEntry(8191868928) != nullptr);
        QCOMPARE(QByteArray(discCatalogEntry(8191868928)->title), QByteArray("BCES00647"));
    }
    void readsEncryptedIsoSectorsAndValidatesBoundaries() {
        QTemporaryDir temp;
        const auto key = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f");
        const auto keyFile = temp.filePath("disc-key.txt");
        write(keyFile, key.toHex().toUpper() + "\r\n");
        QCOMPARE(readDiscKey(keyFile), key);
        write(keyFile, key);
        QCOMPARE(readDiscKey(keyFile), key);
        write(keyFile, QByteArray(32, 'g'));
        QVERIFY_EXCEPTION_THROWN(readDiscKey(keyFile), std::runtime_error);

        constexpr qsizetype block = 2048;
        const auto original = readFile(fixture("iso-0-0.fixture"));
        auto encrypted = original;
        const auto sectors = quint32(encrypted.size() / block);
        qToBigEndian<quint32>(3, encrypted.data());
        qToBigEndian<quint32>(15, encrypted.data() + 12);
        qToBigEndian<quint32>(20, encrypted.data() + 16);
        qToBigEndian<quint32>(20, encrypted.data() + 20);
        qToBigEndian<quint32>(sectors - 1, encrypted.data() + 24);
        qToBigEndian<quint32>(sectors - 1, encrypted.data() + 28);
        for (quint32 lba = 16; lba < sectors - 1; ++lba) {
            if (lba == 20)
                continue;
            QByteArray iv(16, 0);
            qToBigEndian(lba, iv.data() + 12);
            const auto offset = qsizetype(lba) * block;
            encrypted.replace(offset, block, aesBlock(original.mid(offset, block), key, iv, true, true));
        }
        const auto file = temp.filePath("encrypted.iso");
        write(file, encrypted);
        QVERIFY_EXCEPTION_THROWN(DiscImage(file).inspect(), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(DiscImage(file, QByteArray(16, 0)).inspect(), std::runtime_error);
        DiscImage image(file, key);
        const quint64 start = 16 * block - 3;
        const quint64 size = quint64(original.size()) - start - 9;
        QCOMPARE(image.read({{}, {{start, size}}, size}), original.mid(qsizetype(start), qsizetype(size)));
        const auto plan = image.inspect();
        QCOMPARE(plan.title, QString("BCES00647"));
        const auto output = temp.filePath("game");
        image.extract(plan, output);
        image.verifyExtraction(plan, output);
        QCOMPARE(readFile(output + "/PS3_GAME/PARAM.SFO"), readFile(fixture("sfo.fixture")));
        QCOMPARE(readFile(output + "/PS3_GAME/USRDIR/EBOOT.BIN"), QByteArray("SCE\0synthetic", 13));

        const auto firmware = temp.filePath("dev_flash");
        QVERIFY(QDir().mkpath(firmware + "/sys/external"));
        write(firmware + "/sys/external/flashATRAC.pic", "synthetic firmware");
        const auto update = temp.filePath("update.elf");
        write(update, readFile(fixture("npdrm-expected.fixture")));
        write(keyFile, key);
        Inputs inputs;
        inputs.game = file;
        inputs.firmware = firmware;
        inputs.update = update;
        inputs.discKeyFile = keyFile;
        ImportHooks hooks;
        hooks.firmware = [](const QString &) {};
        hooks.profile = [](const QString &, const QString &) { return QString("synthetic disc"); };
        const auto session = temp.filePath("session");
        const auto imported = importSession(inputs, session, false, {}, {}, hooks);
        QVERIFY(imported["import_complete"].toBool());
        const auto ledger = QJsonDocument(imported).toJson();
        QVERIFY(!ledger.contains(keyFile.toUtf8()));
        QVERIFY(!ledger.contains(key.toHex()));
        write(keyFile, key.toHex());
        QCOMPARE(importSession(inputs, session, true, {}, {}, hooks), imported);
        write(keyFile, QByteArray(16, 0));
        QVERIFY_EXCEPTION_THROWN(importSession(inputs, session, true, {}, {}, hooks), std::runtime_error);

        qToBigEndian(sectors, encrypted.data() + 16);
        const auto bad = temp.filePath("bad.iso");
        write(bad, encrypted);
        QVERIFY_EXCEPTION_THROWN(DiscImage(bad, key), std::runtime_error);
    }
    void certifiedFilesMatchFrozenReference() {
        for (bool compressed : {false, true})
            for (int digest : {2, 3, 6}) {
                const auto name = QString("self-%1-%2").arg(int(compressed)).arg(digest);
                const auto bytes = readFile(fixture(name + ".fixture"));
                QCOMPARE(CertifiedFile(bytes, keys()).elf(), readFile(fixture(name + "-expected.fixture")));
                auto bad = bytes;
                bad[bad.size() - 1] = char(quint8(bad.back()) ^ 1);
                QVERIFY_EXCEPTION_THROWN(CertifiedFile(bad, keys()).elf(), std::runtime_error);
                for (int size : {0, 4, 31, 128})
                    QVERIFY_EXCEPTION_THROWN(CertifiedFile(bytes.left(size), keys()).elf(),
                                             std::runtime_error);
            }
        for (const auto &name : {QString("npdrm"), QString("unsigned")})
            QCOMPARE(CertifiedFile(readFile(fixture(name + ".fixture")), keys()).elf(),
                     readFile(fixture(name + "-expected.fixture")));
    }
    void unsupportedExecutableHeaderIdentifiesInput() {
        QTemporaryDir temp;
        const auto path = temp.filePath("EBOOT.BIN");
        const QList<QPair<QByteArray, QString>> samples{
            {"534345000000000200000003", "unsupported version or type"},
            {"7f454c460101", "unsupported class or byte order"},
            {"7f504b47", "Game update (optional)"},
            {"504b0304", "compressed archive"},
        };
        for (const auto &[hex, hint] : samples) {
            const auto bytes = QByteArray::fromHex(hex).leftJustified(32, '\0');
            write(path, bytes);
            try {
                decryptElf(path, {});
                QFAIL("invalid header accepted as an executable");
            } catch (const std::runtime_error &error) {
                const auto message = QString::fromUtf8(error.what());
                QVERIFY(message.contains("Unsupported PS3 executable header"));
                QVERIFY(message.contains(path));
                QVERIFY(message.contains("32 bytes, header " + QString::fromLatin1(bytes.left(12).toHex(' '))));
                QVERIFY(message.contains(hint));
            }
        }
    }
    void missingKeysCancellationAndRedactedErrors() {
        const auto bytes = readFile(fixture("self-1-2.fixture"));
        QVERIFY_EXCEPTION_THROWN(CertifiedFile(bytes, {}), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(CertifiedFile(bytes, keys(), [] { fail("cancelled"); }), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(CertifiedFile(readFile(fixture("npdrm.fixture")), {}), std::runtime_error);
        const QByteArray secret = "must-not-be-in-error-message";
        auto doc = QJsonDocument::fromJson(readFile(fixture("test-keys.json"))).object();
        doc["named"] = QJsonObject{{"secret", QString::fromLatin1(secret)}};
        try {
            KeyStore::parse(QJsonDocument(doc).toJson());
            QFAIL("invalid key file accepted");
        } catch (const std::exception &error) {
            QVERIFY(!QByteArray(error.what()).contains(secret));
        }
        QByteArray text;
        for (int i = 0; i < 2; ++i)
            text += "[pkg]\ntype=PKG\nrevision=" + QByteArray::number(i, 16) +
                    "\nerk=" + keys().roots[0].key.toHex() + "\nriv=" + keys().roots[0].iv.toHex() + "\n";
        QCOMPARE(KeyStore::parse(text).roots.size(), 2);
    }
    void assemblesOnlyRequiredSystemKeys() {
        auto source = QJsonDocument::fromJson(readFile(fixture("test-keys.json"))).object();
        auto roots = source["roots"].toArray();
        auto other = roots.at(0).toObject();
        other["category"] = 1;
        other["self_type"] = 5;
        roots.append(other);
        source["roots"] = roots;
        const auto database = QJsonDocument(source).toJson();
        const QByteArray pupHmac(64, 'x');
        const auto assembled = KeyStore::parse(systemKeyFile(database, pupHmac));
        QCOMPARE(assembled.namedKey("pup_hmac", 64), pupHmac);
        QCOMPARE(assembled.namedKey("np_klic_key", 16), keys().namedKey("np_klic_key", 16));
        QCOMPARE(assembled.namedKey("np_klic_free", 16), keys().namedKey("np_klic_free", 16));
        QCOMPARE(assembled.roots.size(), keys().roots.size());
        QVERIFY(assembled.candidates(1, 5, 0).isEmpty());
        QVERIFY_EXCEPTION_THROWN(systemKeyFile(database, pupHmac.left(63)), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(systemKeyFile(R"({"format":1})", pupHmac), std::runtime_error);
    }
    void authenticatesPupAndPublishesValidatedFirmware() {
        QTemporaryDir temp;
        const auto home = temp.filePath("home");
        int checked = 0;
        auto validate = [&](const QString &path) {
            ++checked;
            QCOMPARE(readFile(QDir(path).filePath("data/font/test.TTF")), QByteArray("owned font fixture"));
            QCOMPARE(readFile(QDir(path).filePath("sys/external/flashATRAC.pic")),
                     QByteArray("owned module fixture"));
        };
        extractFirmware(fixture("firmware.fixture"), home, keys(), {}, {}, validate);
        extractFirmware(fixture("firmware.fixture"), home, keys(), {}, {}, validate);
        QCOMPARE(checked, 2);
        write(home + "/dev_flash/data/font/test.TTF", "modified");
        QVERIFY_EXCEPTION_THROWN(extractFirmware(fixture("firmware.fixture"), home, keys(), {}, {}, validate),
                                 std::runtime_error);
        QCOMPARE(readFile(home + "/dev_flash/data/font/test.TTF"), QByteArray("modified"));
        const auto invalid = temp.filePath("invalid");
        QVERIFY_EXCEPTION_THROWN(extractFirmware(fixture("firmware.fixture"), invalid, keys(), {}, {},
                                                 [](const QString &) { fail("invalid firmware"); }),
                                 std::runtime_error);
        QVERIFY(!QFileInfo::exists(invalid + "/dev_flash"));
        auto pup = readFile(fixture("firmware.fixture"));
        pup[pup.size() - 1] = char(quint8(pup.back()) ^ 1);
        const auto corrupt = temp.filePath("corrupt.fixture");
        write(corrupt, pup);
        QVERIFY_EXCEPTION_THROWN(firmwareArchive(corrupt, keys()), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(firmwareArchive(fixture("firmware.fixture"), {}), std::runtime_error);
    }
    void rejectsUnsafeArchivePathsAndMalformedTar() {
        for (const auto &name :
             {"unsafe-9.fixture", "unsafe-19.fixture", "link-tar.fixture", "duplicate-tar.fixture"})
            QVERIFY_EXCEPTION_THROWN(readTar(readFile(fixture(name)), "dev_flash"), std::runtime_error);
        const auto valid = readFile(fixture("firmware-tar.fixture"));
        QCOMPARE(readTar(valid, "dev_flash").size(), 2);
        auto bad = valid;
        bad[0] = 'x';
        QVERIFY_EXCEPTION_THROWN(readTar(bad), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(readTar(valid.left(511)), std::runtime_error);
        for (const auto &name : {"../escape", "/absolute", "C:/escape", "dev_flash/a:stream", "dev_flash/CON",
                                 "dev_flash/a.", "dev_flash//a"})
            QVERIFY_EXCEPTION_THROWN(archivePath(name), std::runtime_error);
    }
    void extractsRetailAndDebugUpdateAcrossUnalignedChunks() {
        QTemporaryDir temp;
        for (int debug : {0, 1}) {
            const auto home = temp.filePath(QString::number(debug));
            const auto source = fixture(QString("update-%1.fixture").arg(debug));
            const auto before = fileHash(source);
            extractUpdate(source, home, "BCES00647");
            QCOMPARE(readFile(home + "/PARAM.SFO"), readFile(fixture("sfo.fixture")));
            QCOMPARE(readFile(home + "/USRDIR/EBOOT.BIN"), QByteArray("owned update executable"));
            QByteArray expected;
            for (int i = 0; i < 255; ++i)
                expected += char(i);
            QCOMPARE(readFile(home + "/USRDIR/Patched/test.dat"), expected.repeated(5000));
            QCOMPARE(fileHash(source), before);
            const auto wrong = temp.filePath("wrong");
            QVERIFY_EXCEPTION_THROWN(extractUpdate(source, wrong, "BCUS98209"), std::runtime_error);
            QVERIFY(!QFileInfo::exists(wrong));
        }
    }
    void nativeCryptoVectorsLimitsAndAtomicCancellation() {
        const auto key = QByteArray::fromHex("2b7e151628aed2a6abf7158809cf4f3c"),
                   iv = QByteArray::fromHex("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff");
        const auto plain = QByteArray::fromHex("6bc1bee22e409f96e93d7e117393172a");
        QCOMPARE(aesCtr(plain, key, iv), QByteArray::fromHex("874d6191b620e3261bef6864990db6ce"));
        const auto zipped = QByteArray::fromHex("789c4b4c4a0600024d0127");
        QCOMPARE(inflateBounded(zipped, 3), QByteArray("abc"));
        QVERIFY_EXCEPTION_THROWN(inflateBounded(zipped, 2), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(inflateBounded(zipped.left(zipped.size() - 1), 100), std::runtime_error);
        QTemporaryDir temp;
        const auto output = temp.filePath("kept");
        write(output, "previous");
        QVERIFY_EXCEPTION_THROWN(atomicWrite(temp.path(), output, "new", [] { fail("cancelled"); }),
                                 std::runtime_error);
        QCOMPARE(readFile(output), QByteArray("previous"));
#ifndef Q_OS_WIN
        QTemporaryDir outside;
        QVERIFY(QFile::link(outside.path(), temp.filePath("linked")));
        QVERIFY_EXCEPTION_THROWN(atomicWrite(temp.path(), temp.filePath("linked/file"), "unsafe"),
                                 std::runtime_error);
        QVERIFY(QDir(outside.path()).entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty());
#endif
    }
};
QTEST_GUILESS_MAIN(ImportTest)
#include "import_test.moc"

#include "game_generate.h"
#include "ppu_templates.inc"
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>

// Compile the real host adapter without an ELF. Stub only the guest functions
// available to this profile, so an unmapped 1.02 call fails compilation (#91).
int main(int argc, char **argv) {
    if (argc != 4) return 2;
    const QDir root(QString::fromLocal8Bit(argv[2]));
    const QString profile = QString::fromLatin1(argv[3]);
    QTemporaryDir work;
    prepare::require(work.isValid(), "Cannot create frontend fixture");
    auto source = QString::fromUtf8(prepare::readFile(root.filePath("port/frontend_policy.cpp")));
    const QStringList update{"0046B8F8", "0046B388", "0046B3A0", "0046C3F0", "0047CD10"};
    QStringList hooks;
    if (profile == "update102") {
        hooks = update;
        hooks.append("002C51E0");
        prepare::require(source.contains("func_002C51E0(call)"), "Missing 1.02 texture lookup");
    } else {
        if (profile == "eu100")
            hooks = {"0047E590", "0047E020", "0047E038", "0047F088", "0048FA40"};
        else if (profile == "us100")
            hooks = {"0047E1B8", "0047DC48", "0047DC60", "0047ECB0", "0048F668"};
        else
            return 2;
        QMap<QString, QString> lua;
        for (int i = 0; i < update.size(); ++i)
            lua.insert("func_" + update.at(i), "func_" + hooks.at(i));
        source = prepare::bindDiscFrontend(source, lua, 0x1000, 0x2000, 0x3000, 0x4000);
    }

    QByteArray header(headerPreamble);
    for (const auto &pc : hooks)
        header += "void func_" + pc.toLatin1() + "(ppu_context*);\n";
    const auto cpp = work.filePath("frontend_policy.cpp");
    prepare::atomicWrite(work.path(), work.filePath("ppu_recomp.h"), header, {});
    prepare::atomicWrite(work.path(), cpp, source.toUtf8(), {});
    return QProcess::execute(QString::fromLocal8Bit(argv[1]),
                             {"-std=c++20", "-fsyntax-only", "-DBUZZ_ROUND_VOICES=1",
                              "-I" + root.filePath("port"), "-I" + root.filePath("ps3recomp/include"),
                              "-I" + root.filePath("ps3recomp/runtime/ppu"),
                              "-I" + root.filePath("ps3recomp/runtime/memory"), cpp});
}

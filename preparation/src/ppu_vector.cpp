#include "ppu_vector.h"
#include <QHash>
#include <QStringList>

namespace prepare {
namespace {
QString registerRef(int reg) {
    return QStringLiteral("&ctx->vr[%1]").arg(reg);
}

enum class Form {
    Binary, BinarySaturating, BinaryFloat, Ternary, TernarySaturating, TernaryFloat,
    UnaryFloat, Scale, ScaleSaturating, Compare
};

QString runtimeCall(QString mnemonic, quint32 word, const QString &d, const QString &a,
                    const QString &b, const QString &c) {
    // The pinned SDK lowerer recognizes these VX forms by raw opcode even
    // when the diagnostic disassembler prints vmx_xNNN.
    static const QHash<int, QString> extraOpcodes{
        {0x180, "vaddcuw"}, {0x580, "vsubcuw"}, {0x1C4, "vsl"}, {0x2C4, "vsr"},
        {0x40C, "vslo"}, {0x44C, "vsro"}, {0x30E, "vpkpx"}, {0x34E, "vupkhpx"}, {0x3CE, "vupklpx"}
    };
    if (mnemonic.startsWith("vmx_x"))
        mnemonic = extraOpcodes.value(word & 0x7FF);
    if (mnemonic.endsWith('.'))
        mnemonic.chop(1);
    if (mnemonic == "vupkhpx" || mnemonic == "vupklpx" || mnemonic == "vupkhsb" ||
        mnemonic == "vupklsb" || mnemonic == "vupkhsh" || mnemonic == "vupklsh")
        return QStringLiteral("vmx_vupk%1(%2, %3, %4);")
            .arg(mnemonic.right(2), d, b).arg(mnemonic.at(4) == u'l' ? 1 : 0);

    static const auto forms = [] {
        QHash<QString, Form> result;
        const auto add = [&](Form form, const QString &names) {
            for (const auto &name : names.split(' '))
                result.insert(name, form);
        };
        add(Form::Binary, "vrlb vrlh vrlw vslb vslh vslw vsrb vsrh vsrw vsrab vsrah vsraw "
                          "vavgub vavguh vavguw vavgsb vavgsh vavgsw vaddcuw vsubcuw "
                          "vmuleub vmuloub vmulesb vmulosb vmuleuh vmulouh vmulesh vmulosh vsl vsr vslo vsro");
        add(Form::BinarySaturating, "vaddubs vadduhs vadduws vaddsbs vaddshs vaddsws "
                                    "vsububs vsubuhs vsubuws vsubsbs vsubshs vsubsws "
                                    "vsum4ubs vsum4sbs vsum4shs vsum2sws vsumsws "
                                    "vpkuhum vpkuwum vpkuhus vpkuwus vpkshus vpkswus vpkshss vpkswss vpkpx");
        add(Form::BinaryFloat, "vaddfp vsubfp vmaxfp vminfp");
        add(Form::Ternary, "vmladduhm vmsumubm vmsummbm vmsumuhm vmsumshm");
        add(Form::TernarySaturating, "vmhaddshs vmhraddshs vmsumuhs vmsumshs");
        add(Form::TernaryFloat, "vmaddfp vnmsubfp");
        add(Form::UnaryFloat, "vrefp vrsqrtefp vexptefp vlogefp vrfin vrfiz vrfip vrfim");
        add(Form::Scale, "vcfux vcfsx");
        add(Form::ScaleSaturating, "vctuxs vctsxs");
        add(Form::Compare, "vcmpequb vcmpequh vcmpequw vcmpgtub vcmpgtuh vcmpgtuw "
                           "vcmpgtsb vcmpgtsh vcmpgtsw vcmpeqfp vcmpgefp vcmpgtfp vcmpbfp");
        return result;
    }();
    const auto form = forms.constFind(mnemonic);
    if (form == forms.cend())
        return {};

    const QString function = QStringLiteral("vmx_") + mnemonic;
    if (*form == Form::Compare) {
        const auto call = QStringLiteral("%1(%2, %3, %4);").arg(function, d, a, b);
        if (word & (1u << 10))
            return QStringLiteral("{ uint32_t _c6 = %1 ctx->cr = (ctx->cr & ~0xF0u) | (_c6 << 4); }").arg(call);
        return QStringLiteral("(void)") + call;
    }

    QStringList args{d};
    if (*form != Form::UnaryFloat && *form != Form::Scale && *form != Form::ScaleSaturating)
        args << a;
    args << b;
    if (*form == Form::Ternary || *form == Form::TernaryFloat || *form == Form::TernarySaturating)
        args << c;
    if (*form == Form::Scale || *form == Form::ScaleSaturating)
        args << QString::number((word >> 16) & 31);
    if (*form == Form::BinaryFloat || *form == Form::TernaryFloat || *form == Form::UnaryFloat)
        args << QStringLiteral("ctx->vscr");
    if (*form == Form::BinarySaturating || *form == Form::TernarySaturating || *form == Form::ScaleSaturating)
        args << QStringLiteral("&ctx->vscr");
    return QStringLiteral("%1(%2);").arg(function, args.join(QStringLiteral(", ")));
}

QString lowerMemory(const QString &name, quint32 word, const QString &vector) {
    static const QHash<QString, int> elements{
        {"lvebx", 1}, {"lvehx", 2}, {"lvewx", 4}, {"stvebx", 1}, {"stvehx", 2}, {"stvewx", 4}
    };
    const int ra = (word >> 16) & 31;
    const int rb = (word >> 11) & 31;
    auto address = QStringLiteral("ctx->gpr[%1]").arg(rb);
    if (ra != 0)
        address.prepend(QStringLiteral("ctx->gpr[%1] + ").arg(ra));
    if (name == "lvx" || name == "lvxl")
        return QStringLiteral("{ uint64_t ea = (%1) & ~0xFULL; vm_raw_ld16(%2, ea); }").arg(address, vector);
    if (name == "stvx" || name == "stvxl")
        return QStringLiteral("{ uint64_t ea = (%1) & ~0xFULL; vm_raw_st16(ea, %2); }").arg(address, vector);
    if (name == "lvsl" || name == "lvsr") {
        const auto shift = name == "lvsl" ? QStringLiteral("(%1) & 0xF").arg(address)
                                         : QStringLiteral("16 - ((%1) & 0xF)").arg(address);
        return QStringLiteral("{ uint8_t b = (uint8_t)(%1); "
                              "for (int i = 0; i < 16; i++) ((uint8_t*)%2)[i] = b + i; }").arg(shift, vector);
    }
    if (const int size = elements.value(name)) {
        const auto type = QStringLiteral("uint%1_t").arg(size * 8);
        const auto offset = QStringLiteral("{ uint64_t ea = %1; ea &= ~%2ULL; ").arg(address).arg(size - 1);
        if (name.startsWith('l'))
            return offset + QStringLiteral("memset(%1, 0, 16); { %2 _e = VM_RAW_LD(%2, ea); "
                                           "memcpy((uint8_t*)%1 + (ea & 15), &_e, %3); } }")
                                .arg(vector, type).arg(size);
        return offset + QStringLiteral("{ %2 _e; memcpy(&_e, (const uint8_t*)%1 + (ea & 15), %3); "
                                       "VM_RAW_ST(%2, ea, _e); } }").arg(vector, type).arg(size);
    }
    static const QHash<QString, QString> partial{
        {"lvlx", "for (int i = 0; i < 16; i++) d[i] = (sh + (uint32_t)i < 16) ? m[sh + i] : 0;"},
        {"lvrx", "for (int i = 0; i < 16; i++) d[i] = ((uint32_t)i >= 16u - sh) ? m[i - (int)(16u - sh)] : 0;"},
        {"stvlx", "for (uint32_t i = 0; i < 16u - sh; i++) m[sh + i] = s[i];"},
        {"stvrx", "for (uint32_t i = 16u - sh; i < 16u; i++) m[i - (16u - sh)] = s[i];"}
    };
    const auto loop = partial.value(name.endsWith("xl") ? name.chopped(1) : name);
    if (loop.isEmpty())
        return {};
    const auto pointer = name.startsWith('l') ? QStringLiteral("uint8_t* d = (uint8_t*)")
                                              : QStringLiteral("const uint8_t* s = (const uint8_t*)");
    return QStringLiteral("{ uint64_t ea = %1; uint32_t sh = (uint32_t)(ea & 0xF); "
                          "uint8_t* m = vm_base + (uint32_t)(ea & ~0xFULL); %2%3; %4 }")
        .arg(address, pointer, vector, loop);
}

QString lowerInline(const QString &name, quint32 word, const QString &d, const QString &a,
                    const QString &b, const QString &c) {
    if (name == "mtvscr")
        return QStringLiteral("{ const uint8_t* _b = (const uint8_t*)%1; "
                              "ctx->vscr = ((uint32_t)_b[12] << 24 | (uint32_t)_b[13] << 16 | "
                              "(uint32_t)_b[14] << 8 | _b[15]) & 0x00010001u; }").arg(b);
    if (name == "mfvscr")
        return QStringLiteral("{ uint8_t* _d = (uint8_t*)%1; memset(_d, 0, 12); "
                              "_d[12] = 0; _d[13] = (uint8_t)(ctx->vscr >> 16); _d[14] = 0; "
                              "_d[15] = (uint8_t)ctx->vscr; }").arg(d);
    if (name == "vperm")
        return QStringLiteral("{ const uint8_t* a = (const uint8_t*)%1; const uint8_t* b = (const uint8_t*)%2; "
                              "const uint8_t* c = (const uint8_t*)%3; uint8_t tmp[16]; "
                              "for (int i = 0; i < 16; i++) { uint8_t sel = c[i] & 31u; "
                              "tmp[i] = (sel < 16) ? a[sel] : b[sel - 16]; } memcpy(%4, tmp, 16); }")
            .arg(a, b, c, d);
    if (name == "vsldoi") {
        if (word & (1u << 10))
            return {}; // Reserved bit in the shift encoding.
        return QStringLiteral("{ uint8_t tmp[32]; memcpy(tmp, %1, 16); memcpy(tmp+16, %2, 16); "
                              "memcpy(%3, tmp + %4, 16); }").arg(a, b, d).arg((word >> 6) & 15);
    }

    static const QHash<QString, QString> logic{
        {"vxor", "a[i] ^ b[i]"}, {"vor", "a[i] | b[i]"}, {"vand", "a[i] & b[i]"},
        {"vandc", "a[i] & ~b[i]"}, {"vnor", "~(a[i] | b[i])"}, {"vsel", "(a[i] & ~c[i]) | (b[i] & c[i])"}
    };
    if (const auto expression = logic.value(name); !expression.isEmpty()) {
        const auto mask = name == "vsel" ? QStringLiteral("const uint64_t* c = (const uint64_t*)%1; ").arg(c)
                                        : QString();
        return QStringLiteral("{ uint64_t* d = (uint64_t*)%1; const uint64_t* a = (const uint64_t*)%2; "
                              "const uint64_t* b = (const uint64_t*)%3; %4"
                              "for (int i = 0; i < 2; i++) d[i] = %5; }").arg(d, a, b, mask, expression);
    }

    static const QHash<QChar, int> laneWidths{{u'b', 1}, {u'h', 2}, {u'w', 4}};
    const bool splat = name.startsWith("vsplt");
    const bool merge = name.startsWith("vmrg");
    const bool extrema = name.startsWith("vmin") || name.startsWith("vmax");
    const bool modular = (name.startsWith("vadd") || name.startsWith("vsub")) && name.endsWith('m');
    if (!splat && !merge && !extrema && !modular)
        return {};
    const int width = laneWidths.value(name.at(name.size() - (modular ? 2 : 1)));
    if (width == 0)
        return {};
    const int lanes = 16 / width;
    const auto type = QStringLiteral("uint%1_t").arg(width * 8);
    if (splat) {
        const int field = (word >> 16) & 31;
        if (name.startsWith("vspltis")) {
            const int immediate = field >= 16 ? field - 32 : field;
            return QStringLiteral("{ uint8_t* d = (uint8_t*)%1; uint32_t value = (uint32_t)(int32_t)%2; "
                                  "for (int i = 0; i < 16; i++) d[i] = (uint8_t)(value >> (8 * (%3 - 1 - i % %3))); }")
                .arg(d).arg(immediate).arg(width);
        }
        return QStringLiteral("{ %1* d = (%1*)%2; const %1* b = (const %1*)%3; %1 value = b[%4]; "
                              "for (int i = 0; i < %5; i++) d[i] = value; }")
            .arg(type, d, b).arg(field & (lanes - 1)).arg(lanes);
    }
    if (merge)
        return QStringLiteral("{ const %1* a = (const %1*)%2; const %1* b = (const %1*)%3; %1 tmp[%4]; "
                              "for (int i = 0; i < %5; i++) { tmp[i*2] = a[%6+i]; tmp[i*2+1] = b[%6+i]; } "
                              "memcpy(%7, tmp, 16); }")
            .arg(type, a, b).arg(lanes).arg(lanes / 2).arg(name.at(4) == u'h' ? 0 : lanes / 2).arg(d);

    QString result;
    if (modular)
        result = name.startsWith("vadd") ? QStringLiteral("x + y") : QStringLiteral("x - y");
    else {
        const auto compareType = name.at(4) == u's' ? type.mid(1) : type;
        result = QStringLiteral("((%1)x %2 (%1)y) ? x : y").arg(compareType, name.startsWith("vmin") ? "<" : ">");
    }
    return QStringLiteral("{ const uint8_t* a = (const uint8_t*)%1; const uint8_t* b = (const uint8_t*)%2; "
                          "uint8_t tmp[16]; for (int i = 0; i < %3; i++) { uint32_t x = 0, y = 0; "
                          "for (int k = 0; k < %4; k++) { x = (x << 8) | a[i*%4+k]; y = (y << 8) | b[i*%4+k]; } "
                          "uint32_t r = %5; for (int k = 0; k < %4; k++) tmp[i*%4+k] = (uint8_t)(r >> (8*(%4-1-k))); } "
                          "memcpy(%6, tmp, 16); }").arg(a, b).arg(lanes).arg(width).arg(result, d);
}
} // namespace

QString lowerPpuVector(const PpuInstruction &instruction) {
    const auto word = instruction.raw;
    const auto opcode = word >> 26;
    if (opcode != 4 && opcode != 31)
        return {};
    if (opcode == 31 && !instruction.mnemonic.startsWith("lv") && !instruction.mnemonic.startsWith("stv"))
        return {};
    const auto d = registerRef((word >> 21) & 31);
    if (opcode == 31)
        return lowerMemory(instruction.mnemonic, word, d);
    const auto a = registerRef((word >> 16) & 31), b = registerRef((word >> 11) & 31);
    const auto c = registerRef((word >> 6) & 31);
    if (const auto call = runtimeCall(instruction.mnemonic, word, d, a, b, c); !call.isEmpty())
        return call;
    return lowerInline(instruction.mnemonic, word, d, a, b, c);
}
} // namespace prepare

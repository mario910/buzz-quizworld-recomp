#include "ppu_emit.h"
#include "ppu_functions.h"
#include "ppu_scalar.h"
#include "ppu_vector.h"
#include <QBitArray>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QSet>
#include <QTemporaryDir>
#include <algorithm>
#include <iterator>
#include <optional>
#include <set>

namespace prepare {
namespace {
#include "ppu_templates.inc"

constexpr quint64 AddressLimit = quint64(1) << 32;
constexpr qsizetype ChunkBytes = 2 * 1024 * 1024;
using Address = quint64;
using Bounds = QMap<Address, Address>;

QString hex(Address value) {
    return QString::number(value, 16).toUpper().rightJustified(8, '0');
}
QString literal(Address value) {
    return "0x" + hex(value) + "u";
}
QString function(Address value) {
    return "func_" + hex(value);
}
QString label(Address value) {
    return "loc_" + hex(value);
}

enum class Destination { Direct, LinkRegister, CountRegister };
struct Branch {
    Destination destination;
    quint32 target;
    bool link;
    int options;
    int crBit;

    bool unconditional() const { return (options & 20) == 20; }
    bool getsPc(Address pc) const {
        return link && unconditional() && destination == Destination::Direct && target == quint32(pc + 4);
    }

    QString condition() const {
        QStringList terms;
        // CTR is decremented even if the CR test will fail.
        if (!(options & 4))
            terms << ((options & 2) ? "(--ctx->ctr == 0)" : "(--ctx->ctr != 0)");
        if (!(options & 16)) {
            const auto test = QStringLiteral("((ctx->cr >> %1) & 1)").arg(31 - crBit);
            terms << ((options & 8) ? test : "(!" + test + ")");
        }
        return terms.join(" && ");
    }
};

quint32 signExtend(quint32 value, quint32 sign) {
    return (value ^ sign) - sign;
}

std::optional<Branch> decodeBranch(quint32 word, quint32 address) {
    const auto primary = word >> 26;
    const bool link = word & 1;
    const int options = (word >> 21) & 31, crBit = (word >> 16) & 31;
    if (primary == 18 || primary == 16) {
        const auto displacement = primary == 18 ? signExtend(word & 0x03FFFFFC, 0x02000000)
                                               : signExtend(word & 0x0000FFFC, 0x00008000);
        const quint32 target = (word & 2) ? displacement : address + displacement;
        return Branch{Destination::Direct, target, link, primary == 18 ? 20 : options, crBit};
    }
    if (primary == 19) {
        const auto extended = (word >> 1) & 1023;
        if (extended == 16 || extended == 528)
            return Branch{extended == 16 ? Destination::LinkRegister : Destination::CountRegister,
                          0, link, options, crBit};
    }
    return {};
}

struct TextSegment {
    Address start, end;
    QByteArray bytes;
};

class Code {
  public:
    explicit Code(const ElfImage &elf) {
        for (const auto &segment : elf.segments()) {
            if (segment.type != 1 || !(segment.flags & 1) || segment.fileSize < 4)
                continue;
            require(segment.address % 4 == 0 && segment.address < AddressLimit &&
                        segment.fileSize <= AddressLimit - segment.address, "Invalid PPU text range.");
            const auto size = segment.fileSize & ~quint64(3);
            segments_.append({segment.address, segment.address + size, elf.fileBytes(segment.offset, size)});
        }
        std::sort(segments_.begin(), segments_.end(), [](const auto &a, const auto &b) { return a.start < b.start; });
        for (qsizetype i = 1; i < segments_.size(); ++i)
            require(segments_[i - 1].end <= segments_[i].start, "Overlapping PPU text ranges.");
    }

    const TextSegment *segment(Address address) const {
        const auto next = std::upper_bound(segments_.cbegin(), segments_.cend(), address,
                                           [](Address key, const auto &span) { return key < span.start; });
        if (next == segments_.cbegin() || address >= std::prev(next)->end)
            return nullptr;
        return &*std::prev(next);
    }

    const QVector<TextSegment> &segments() const { return segments_; }

  private:
    QVector<TextSegment> segments_;
};

Address addressField(const QJsonObject &object, const char *name) {
    bool ok = false;
    const auto value = object.value(QLatin1String(name)).toString().toULongLong(&ok, 0);
    require(ok && value <= AddressLimit, QStringLiteral("Invalid PPU metadata field %1.").arg(QLatin1String(name)));
    return value;
}

quint32 wordAt(const TextSegment &segment, Address address) {
    return qFromBigEndian<quint32>(segment.bytes.constData() + (address - segment.start));
}

QString lowerInstruction(quint32 word, Address pc, quint32 toc = 0) {
    const auto instruction = decodePpu(word, quint32(pc));
    const auto vector = lowerPpuVector(instruction);
    return vector.isEmpty() ? lowerPpuScalar(instruction, toc) : vector;
}

struct Descriptor {
    quint32 entry, toc;
};
using Descriptors = QHash<Address, Descriptor>;

struct MemoryTable {
    Address base = 0, end = 0;
    QVector<Address> targets;
};

struct JumpTables {
    QHash<Address, MemoryTable> dispatch;
    Bounds inlineData;

    bool isData(Address address) const {
        const auto next = inlineData.upperBound(address);
        return next != inlineData.cbegin() && address < std::prev(next).value();
    }

    Address clip(Address start, Address end) const {
        const auto next = inlineData.upperBound(start);
        return next == inlineData.cend() ? end : std::min(end, next.key());
    }
};

int rd(quint32 word) { return (word >> 21) & 31; }
int ra(quint32 word) { return (word >> 16) & 31; }
int rb(quint32 word) { return (word >> 11) & 31; }

bool isAdd(quint32 word) {
    return (word & 0xFC0007FF) == 0x7C000214;
}

bool isLoad(quint32 word) {
    return word >> 26 == 32 || (word & 0xFC000003) == 0xE8000000;
}

std::optional<Address> lastDefinition(const TextSegment &segment, Address begin, Address end, int reg) {
    const auto name = QStringLiteral("r%1").arg(reg);
    for (auto pc = end; pc > begin;) {
        pc -= 4;
        const auto word = wordAt(segment, pc);
        if (const auto branch = decodeBranch(word, quint32(pc))) {
            if (branch->link || branch->unconditional())
                break;
            continue;
        }
        const auto instruction = decodePpu(word, quint32(pc));
        if (instruction.mnemonic == ".word")
            break;
        if (instruction.mnemonic.startsWith("st") || instruction.mnemonic.startsWith("cmp") ||
            instruction.mnemonic.startsWith("mt") || instruction.mnemonic.startsWith("lf"))
            continue;
        const auto comma = instruction.operands.indexOf(',');
        const auto operands = QStringView(instruction.operands);
        if ((comma < 0 ? operands : operands.left(comma)).trimmed() == name)
            return pc;
    }
    return {};
}

std::optional<quint32> readTableBase(const ElfImage &elf, const TextSegment &segment, Address begin,
                                     Address before, int reg, quint32 toc, int depth = 0) {
    if (reg == 2 && toc)
        return toc;
    const auto definition = lastDefinition(segment, begin, before, reg);
    if (!definition)
        return {};
    const auto word = wordAt(segment, *definition);
    const auto primary = word >> 26;
    if ((primary == 14 || primary == 15) && ra(word) == 0) {
        const auto value = signExtend(word & 0xFFFF, 0x8000);
        return primary == 15 ? value << 16 : value;
    }
    if (depth == 3 || (!isLoad(word) && primary != 14 && primary != 15) || ra(word) == 0)
        return {};
    const auto base = readTableBase(elf, segment, begin, *definition, ra(word), toc, depth + 1);
    if (!base)
        return {};
    const bool wide = primary == 58;
    const auto offset = signExtend(word & (wide ? 0xFFFC : 0xFFFF), 0x8000);
    const quint32 address = *base + (primary == 15 ? offset << 16 : offset);
    if (primary == 14 || primary == 15)
        return address;
    const auto bytes = elf.virtualBytes(address, wide ? 8 : 4);
    if (bytes.isEmpty() || (wide && be32(bytes, 0) != 0))
        return {};
    return be32(bytes, wide ? 4 : 0);
}

MemoryTable readJumpTable(const ElfImage &elf, const Code &code, quint32 base, bool relative,
                          Address pc, Address codeEnd) {
    if (base % 4)
        return {};
    MemoryTable table{base, base, {}};
    Address firstForwardTarget = AddressLimit;
    for (int i = 0; i < 4096; ++i) {
        const Address entry = Address(base) + 4 * i;
        if (entry >= firstForwardTarget)
            break;
        const auto bytes = elf.virtualBytes(entry, 4);
        if (bytes.isEmpty())
            break;
        const auto value = be32(bytes, 0);
        const Address target = relative ? quint32(base + value) : value;
        if (target % 4 || target == pc || target == base || target >= codeEnd || !code.segment(target))
            break;
        if (target > base)
            firstForwardTarget = std::min(firstForwardTarget, target);
        table.targets.append(target);
        table.end = entry + 4;
    }
    std::sort(table.targets.begin(), table.targets.end());
    table.targets.erase(std::unique(table.targets.begin(), table.targets.end()), table.targets.end());
    return table;
}

MemoryTable memoryJumpTargets(const ElfImage &elf, const Code &code, const TextSegment &segment,
                              Address pc, Address codeEnd, const QVector<Address> &tocs) {
    if (pc - segment.start < 8)
        return {};
    const auto begin = pc - std::min<Address>(pc - segment.start, 120 * 4);
    const Address cursor = pc - 4;
    const auto mtctr = wordAt(segment, cursor);
    if ((mtctr & 0xFC1FFFFF) != 0x7C0903A6)
        return {};
    const auto dest = rd(mtctr);
    const auto def = lastDefinition(segment, begin, cursor, dest);
    if (!def)
        return {};
    const auto value = wordAt(segment, *def);
    const bool relative = isAdd(value);
    const QVector<int> candidates = relative ? QVector<int>{ra(value), rb(value)} : QVector<int>{-1};
    MemoryTable best;
    int bestNear = 0;
    for (const int offsetReg : candidates) {
        auto loadPc = relative ? lastDefinition(segment, begin, *def, offsetReg) : def;
        if (!loadPc)
            continue;
        auto load = wordAt(segment, *loadPc);
        // A signed table entry can travel through extsw before the base add.
        if ((load & 0xFC0007FF) == 0x7C0007B4 && relative) {
            loadPc = lastDefinition(segment, begin, *loadPc, rd(load));
            if (!loadPc)
                continue;
            load = wordAt(segment, *loadPc);
        }
        auto basePc = *loadPc;
        QVector<int> operands;
        const auto opcode = load & 0xFC0007FF;
        const bool indexed = opcode == 0x7C00002E || opcode == 0x7C0002AA;
        if (indexed) {
            operands = {ra(load), rb(load)};
        } else if (load >> 26 == 32 && (load & 0xFFFF) == 0 && ra(load) != 0) {
            const auto address = lastDefinition(segment, begin, *loadPc, ra(load));
            if (!address)
                continue;
            const auto add = wordAt(segment, *address);
            if (!isAdd(add))
                continue;
            operands = {ra(add), rb(add)};
            basePc = *address;
        }
        for (qsizetype operand = 0; operand < operands.size(); ++operand) {
            const int baseReg = operands[operand];
            // rA=0 in an indexed load means zero; it cannot be the table base.
            if (indexed && operand == 0 && baseReg == 0)
                continue;
            for (const auto toc : tocs) {
                const auto base = readTableBase(elf, segment, begin, basePc, baseReg, quint32(toc));
                if (!base)
                    continue;
                if (relative) {
                    // The address computation and final addition sometimes
                    // reload the same TOC slot into different registers.
                    const auto addBaseReg = offsetReg == ra(value) ? rb(value) : ra(value);
                    const auto addBase = readTableBase(elf, segment, begin, *def, addBaseReg, quint32(toc));
                    if (addBase != base)
                        continue;
                }
                auto table = readJumpTable(elf, code, *base, relative, pc, codeEnd);
                const auto near = int(std::count_if(table.targets.cbegin(), table.targets.cend(), [pc](Address target) {
                    return target + 0x40000 > pc && target < pc + 0x40000;
                }));
                if (qMakePair(near, table.targets.size()) > qMakePair(bestNear, best.targets.size())) {
                    bestNear = near;
                    best = std::move(table);
                }
            }
        }
    }
    return best;
}

JumpTables findMemoryTables(const ElfImage &elf, const Code &code, Address codeEnd,
                           const QVector<Address> &tocs, const Cancel &cancel) {
    JumpTables tables;
    for (const auto &segment : code.segments()) {
        for (auto pc = segment.start; pc < std::min(segment.end, codeEnd); pc += 4) {
            if ((pc & 0x3FFF) == 0)
                cancelled(cancel);
            if (wordAt(segment, pc) != 0x4E800420)
                continue;
            auto table = memoryJumpTargets(elf, code, segment, pc, codeEnd, tocs);
            if (table.targets.isEmpty())
                continue;
            // Only remove function seeds for a table directly following its
            // non-fallthrough dispatcher. Other tables may sit in a data segment.
            if (table.base == pc + 4)
                tables.inlineData.insert(table.base, table.end);
            tables.dispatch.insert(pc, std::move(table));
        }
    }
    return tables;
}

QVector<Address> constantJumpTargets(const TextSegment &segment, Address start, Address pc) {
    // A table-less computed jump can enter any instruction in a short
    // unrolled run: li/lis, optional addi/addis, add index, mtctr, bctr.
    if (pc - start < 12 || wordAt(segment, pc) != 0x4E800420)
        return {};
    const auto mtctr = wordAt(segment, pc - 4), add = wordAt(segment, pc - 8);
    if ((mtctr & 0xFC1FFFFF) != 0x7C0903A6 || (add & 0xFC0007FF) != 0x7C000214)
        return {};
    const auto reg = (mtctr >> 21) & 31;
    const auto left = (add >> 16) & 31, right = (add >> 11) & 31;
    if (((add >> 21) & 31) != reg || (left == reg) == (right == reg))
        return {};
    quint32 base = 0;
    for (Address cursor = pc - 12;; cursor -= 4) {
        const auto word = wordAt(segment, cursor);
        const auto primary = word >> 26, input = (word >> 16) & 31;
        if ((primary != 14 && primary != 15) || ((word >> 21) & 31) != reg)
            return {};
        const auto immediate = signExtend(word & 0xFFFF, 0x8000);
        base += primary == 15 ? immediate << 16 : immediate;
        if (!input)
            break;
        if (input != reg || cursor == start || pc - cursor == 120)
            return {};
    }

    if (base % 4 || base < segment.start || base >= segment.end || base + 0x1000ull < pc || base > pc + 0x1000)
        return {};
    QVector<Address> targets;
    for (Address target = base; target < segment.end && targets.size() < 64; target += 4) {
        if (target == pc)
            return {};
        targets.append(target);
        const auto branch = decodeBranch(wordAt(segment, target), quint32(target));
        if (branch && !branch->link && branch->unconditional())
            return targets;
    }
    return {};
}

struct Flow {
    QBitArray reached;
    QSet<Address> labels, external, direct;
    QMap<Address, QVector<Address>> computed;
    bool fallsThrough = false;
};

Flow follow(Address start, Address end, const TextSegment &segment, const JumpTables &tables,
            const Descriptors &descriptors, const Cancel &cancel) {
    Flow flow{QBitArray(qsizetype((end - start) / 4)), {}, {}, {}, {}};
    QVector<Address> pending{start};
    const auto followTarget = [&](Address target, bool call) {
        if (!call && target >= start && target < end) {
            flow.labels.insert(target);
            pending.append(target);
        } else
            flow.external.insert(target);
    };
    while (!pending.isEmpty()) {
        cancelled(cancel);
        for (auto pc = pending.takeLast(); pc < end; pc += 4) {
            if ((pc & 0x3FFF) == 0)
                cancelled(cancel);
            const auto index = qsizetype((pc - start) / 4);
            if (flow.reached.testBit(index))
                break;
            flow.reached.setBit(index);
            const auto word = wordAt(segment, pc);
            const auto branch = decodeBranch(word, quint32(pc));
            // An unsupported instruction traps in the diagnostic output, so
            // it cannot make padding after it reachable by fallthrough.
            if (!branch && lowerInstruction(word, pc).isEmpty())
                break;
            if (branch && !branch->getsPc(pc)) {
                if (branch->destination == Destination::Direct) {
                    const auto descriptor = branch->link ? descriptors.constFind(branch->target) : descriptors.cend();
                    const auto target = descriptor == descriptors.cend() ? branch->target : descriptor->entry;
                    flow.direct.insert(target);
                    followTarget(target, branch->link);
                }
                if (branch->destination == Destination::CountRegister && branch->unconditional() && !branch->link) {
                    const auto table = tables.dispatch.constFind(pc);
                    auto targets = table == tables.dispatch.cend() ? constantJumpTargets(segment, start, pc) : table->targets;
                    if (!targets.isEmpty()) {
                        for (const auto target : targets)
                            followTarget(target, false);
                        flow.computed.insert(pc, std::move(targets));
                    }
                }
                if (!branch->link && branch->unconditional())
                    break;
            }
            if (pc + 4 == end) {
                flow.fallsThrough = true;
                flow.external.insert(end);
            }
        }
    }
    return flow;
}

Bounds planBounds(const QJsonArray &discovered, const Code &code, Address codeEnd,
                  const QMap<Address, quint32> &imports, const JumpTables &tables,
                  const Descriptors &descriptors, const Cancel &cancel) {
    Bounds bounds;
    for (const auto &value : discovered) {
        const auto entry = value.toObject();
        const auto start = addressField(entry, "start"), end = addressField(entry, "end");
        const auto *segment = code.segment(start);
        if (!segment || start >= codeEnd || tables.isData(start))
            continue;
        require(start % 4 == 0 && end % 4 == 0 && start < end,
                "Invalid discovered PPU function bounds at " + literal(start) + ".");
        bounds.insert(start, tables.clip(start, std::min({end, segment->end, codeEnd})));
    }
    for (auto it = imports.cbegin(); it != imports.cend(); ++it) {
        const auto *segment = code.segment(it.key());
        require(it.key() % 4 == 0 && segment, "Invalid PPU import address.");
        const auto nextImport = std::next(it);
        const auto end = std::min({it.key() + 0x20, segment->end,
                                  nextImport == imports.cend() ? AddressLimit : nextImport.key()});
        for (auto inner = bounds.upperBound(it.key()); inner != bounds.end() && inner.key() < end;)
            inner = bounds.erase(inner);
        bounds.insert(it.key(), end);
    }
    for (auto it = bounds.begin(); it != bounds.end(); ++it) {
        const auto next = std::next(it);
        if (next != bounds.end())
            it.value() = std::min(it.value(), next.key());
    }

    // Cross-function jumps and directly called interior addresses must have an
    // independently callable entry. Split at those destinations before emission.
    std::set<Address> pending;
    for (auto it = bounds.cbegin(); it != bounds.cend(); ++it)
        pending.insert(it.key());
    while (!pending.empty()) {
        cancelled(cancel);
        const auto start = *pending.begin();
        pending.erase(pending.begin());
        if (imports.contains(start))
            continue;
        const auto flow = follow(start, bounds.value(start), *code.segment(start), tables, descriptors, cancel);
        auto targets = flow.external.values();
        std::sort(targets.begin(), targets.end());
        for (const auto target : targets) {
            const auto *segment = code.segment(target);
            if (!segment || bounds.contains(target) || tables.isData(target))
                continue;
            if (start < codeEnd && target >= codeEnd) {
                if (!flow.direct.contains(target))
                    continue;
                const auto word = wordAt(*segment, target);
                if (!decodeBranch(word, quint32(target)) && lowerInstruction(word, target).isEmpty())
                    continue;
            }
            const auto next = bounds.upperBound(target);
            auto end = tables.clip(target, std::min(segment->end, target + 0x6000));
            if (target < codeEnd)
                end = std::min(end, codeEnd);
            if (next != bounds.end())
                end = std::min(end, next.key());
            if (next != bounds.begin()) {
                auto owner = std::prev(next);
                if (target < owner.value()) {
                    if (imports.contains(owner.key()))
                        continue;
                    end = owner.value();
                    owner.value() = target;
                    pending.insert(owner.key());
                }
            }
            bounds.insert(target, end);
            pending.insert(target);
        }
    }
    return bounds;
}

struct Coverage {
    qsizetype unsupported = 0, unresolved = 0, instructions = 0;
    QJsonArray examples;

    QString trap(Address pc, quint32 word, const QString &reason, bool missingTarget = false) {
        if (missingTarget)
            ++unresolved;
        else
            ++unsupported;
        if (examples.size() < 24)
            examples.append(QJsonObject{{"pc", literal(pc)}, {"word", literal(word)}, {"reason", reason}});
        return "std::abort(); /* " + reason + " */";
    }
};

QString tail(Address target) {
    return "{ g_trampoline_fn = +[](void* p) { " + function(target) +
           "(static_cast<ppu_context*>(p)); }; return; }";
}

QString lowerBranch(const Branch &branch, Address pc, quint32 word, Address start, Address end,
                    const Bounds &bounds, const QVector<Address> &computed, const Descriptors &descriptors,
                    Coverage &coverage) {
    const auto condition = branch.condition();
    const auto next = literal(quint32(pc + 4));
    const auto guarded = [&](const QString &statement) {
        return condition.isEmpty() ? statement : "if (" + condition + ") { " + statement + " }";
    };
    const auto setLink = branch.link ? "ctx->lr = " + next + "; " : QString();
    const auto jump = [&](Address target) {
        if (target >= start && target < end)
            return "goto " + label(target) + ";";
        if (bounds.contains(target))
            return tail(target);
        return coverage.trap(pc, word, "Direct branch target outside generated functions", true);
    };
    switch (branch.destination) {
    case Destination::Direct:
        if (branch.getsPc(pc))
            return setLink;
        if (!branch.link)
            return guarded(jump(branch.target));
        if (bounds.contains(branch.target))
            return setLink + guarded(function(branch.target) + "(ctx); DRAIN_TRAMPOLINE(ctx);");
        if (const auto descriptor = descriptors.constFind(branch.target);
            descriptor != descriptors.cend() && bounds.contains(descriptor->entry)) {
            return setLink + guarded("{ const uint64_t savedToc = ctx->gpr[2]; ctx->gpr[2] = " +
                                     literal(descriptor->toc) + "; " + function(descriptor->entry) +
                                     "(ctx); DRAIN_TRAMPOLINE(ctx); ctx->gpr[2] = savedToc; }");
        }
        return setLink + guarded(coverage.trap(pc, word, "Direct call target outside generated functions", true));
    case Destination::LinkRegister:
        if (!branch.link)
            return guarded("return;");
        return "{ const uint32_t target = (uint32_t)ctx->lr & ~3u; " + setLink +
               guarded("ps3_indirect_call_to(ctx, target); DRAIN_TRAMPOLINE(ctx);") + " }";
    case Destination::CountRegister:
        if (!(branch.options & 4))
            return coverage.trap(pc, word, "Reserved count-register branch options");
        if (!computed.isEmpty()) {
            QString dispatch = "/* PPU dispatch " + literal(pc) + " */ switch ((uint32_t)ctx->ctr & ~3u) { ";
            for (const auto target : computed)
                dispatch += "case " + literal(target) + ": " + jump(target) + " ";
            return dispatch + "default: ps3_indirect_call(ctx); DRAIN_TRAMPOLINE(ctx); return; }";
        }
        return setLink + guarded(QStringLiteral("ps3_indirect_call(ctx); DRAIN_TRAMPOLINE(ctx);") +
                                  (branch.link ? "" : " return;"));
    }
    return {};
}

QByteArray emitFunction(Address start, Address end, const TextSegment &segment, const Bounds &bounds,
                        const QMap<Address, quint32> &imports, const JumpTables &tables,
                        const Descriptors &descriptors, quint32 toc, Coverage &coverage, const Cancel &cancel) {
    QByteArray output = ("void " + function(start) + "(ppu_context* ctx)\n{\n").toUtf8();
    const auto import = imports.constFind(start);
    if (import != imports.cend())
        return output + ("    ps3_hle_call(" + literal(import.value()) + ", ctx);\n}\n\n").toUtf8();

    const auto flow = follow(start, end, segment, tables, descriptors, cancel);
    for (Address pc = start; pc < end; pc += 4) {
        if ((pc & 0x3FFF) == 0)
            cancelled(cancel);
        if (!flow.reached.testBit(qsizetype((pc - start) / 4)))
            continue;
        const auto word = wordAt(segment, pc);
        if (flow.labels.contains(pc))
            output += (label(pc) + ": ;\n").toUtf8();
        QString statement;
        if (const auto branch = decodeBranch(word, quint32(pc))) {
            statement = lowerBranch(*branch, pc, word, start, end, bounds, flow.computed.value(pc),
                                    descriptors, coverage);
        } else {
            statement = lowerInstruction(word, pc, toc);
            if (statement.isEmpty())
                statement = coverage.trap(pc, word, "Unsupported PPU instruction");
        }
        ++coverage.instructions;
        output += ("    " + statement.trimmed() + "\n").toUtf8();
    }
    if (flow.fallsThrough) {
        const auto continuation = bounds.contains(end) ? tail(end) :
            coverage.trap(end - 4, wordAt(segment, end - 4), "Fallthrough outside generated functions", true);
        output += ("    " + continuation + "\n").toUtf8();
    }
    return output + "}\n\n";
}
} // namespace

QJsonObject emitPpuProgram(const ElfImage &elf, const QString &directory, bool allowIncomplete, const Cancel &cancel,
                           quint64 codeEnd) {
    require(codeEnd != 0 && codeEnd <= AddressLimit && codeEnd % 4 == 0, "Invalid PPU code end.");
    const auto target = QFileInfo(directory).absoluteFilePath();
    const auto parent = QFileInfo(target).absolutePath();
    require(!QFileInfo::exists(target) && !QFileInfo(target).isSymLink(), "PPU output directory already exists.");
    require(QDir().mkpath(parent), "Cannot create PPU output parent.");
    rejectLinks(parent, target);
    QTemporaryDir staging(QDir(parent).filePath(".ppu-stage-XXXXXX"));
    require(staging.isValid(), "Cannot create PPU output staging directory.");
    const QDir output(staging.path());

    const auto analysis = analyzePpu(elf, cancel);
    const Code code(elf);
    QMap<Address, quint32> imports;
    for (const auto &value : analysis.imports) {
        const auto entry = value.toObject();
        const auto nid = addressField(entry, "nid");
        require(nid < AddressLimit, "Invalid PPU import NID.");
        imports.insert(addressField(entry, "stub"), quint32(nid));
    }
    QSet<Address> tocs;
    Descriptors descriptors;
    for (const auto &value : analysis.functions) {
        const auto entry = value.toObject();
        const auto toc = addressField(entry, "toc"), opd = addressField(entry, "opd");
        const auto start = addressField(entry, "start");
        tocs.insert(toc);
        if (opd % 4 == 0 && !code.segment(opd) && start % 4 == 0 && code.segment(start) &&
            toc != 0 && toc < AddressLimit)
            descriptors.insert(opd, {quint32(start), quint32(toc)});
    }
    const quint32 toc = tocs.size() == 1 ? quint32(*tocs.cbegin()) : 0;
    auto tocCandidates = tocs.values();
    if (tocCandidates.isEmpty())
        tocCandidates.append(0); // Linked immediates can supply a base without an OPD or TOC.
    std::sort(tocCandidates.begin(), tocCandidates.end());
    const auto tables = findMemoryTables(elf, code, codeEnd, tocCandidates, cancel);
    const auto bounds = planBounds(findPpuFunctions(elf, analysis.functions, cancel), code, codeEnd,
                                   imports, tables, descriptors, cancel);
    require(!bounds.isEmpty(), "No PPU functions found.");

    QByteArray header(headerPreamble), table("#include \"ppu_recomp.h\"\n\nconst func_entry function_table[] = {\n");
    QByteArray source = QByteArray(sourcePreamble) + "\n#include <cstdlib>\n\n";
    const auto preambleSize = source.size();
    Coverage coverage;
    int chunks = 0;
    const auto flush = [&] {
        const auto name = QStringLiteral("ppu_recomp_%1.cpp").arg(chunks++, 3, 10, QLatin1Char('0'));
        atomicWrite(output.path(), output.filePath(name), source, cancel);
        source.truncate(preambleSize);
    };
    for (auto it = bounds.cbegin(); it != bounds.cend(); ++it) {
        cancelled(cancel);
        const auto start = it.key();
        const auto name = function(start);
        header += ("void " + name + "(ppu_context* ctx);\n").toUtf8();
        table += ("    { 0x" + hex(start) + "ULL, " + name + ", \"" + name + "\" },\n").toUtf8();
        const auto body = emitFunction(start, it.value(), *code.segment(start), bounds, imports, tables,
                                       descriptors, toc, coverage, cancel);
        if (source.size() > preambleSize && source.size() + body.size() > ChunkBytes)
            flush();
        source += body;
    }
    flush();
    table += "    { 0, nullptr, nullptr }\n};\nconst uint64_t function_table_count = " +
             QByteArray::number(bounds.size()) + ";\n";
    QJsonObject report{{"functions", bounds.size()}, {"instructions", coverage.instructions},
                       {"unsupported", coverage.unsupported}, {"unresolved", coverage.unresolved},
                       {"chunks", chunks}, {"memory_jump_tables", tables.dispatch.size()}, {"examples", coverage.examples}};
    if (!allowIncomplete && (coverage.unsupported || coverage.unresolved)) {
        const auto first = coverage.examples.first().toObject();
        fail(QStringLiteral("Incomplete PPU lift (%1 unsupported, %2 unresolved). First issue at %3 (%4): %5.")
                 .arg(coverage.unsupported).arg(coverage.unresolved)
                 .arg(first.value("pc").toString(), first.value("word").toString(), first.value("reason").toString()));
    }
    atomicWrite(output.path(), output.filePath("ppu_recomp.h"), header, cancel);
    atomicWrite(output.path(), output.filePath("ppu_function_table.cpp"), table, cancel);
    atomicWrite(output.path(), output.filePath("ppu-coverage.json"), QJsonDocument(report).toJson(), cancel);
    cancelled(cancel);
    require(!QFileInfo::exists(target) && !QFileInfo(target).isSymLink() && QDir().rename(output.path(), target),
            "Cannot publish PPU output directory.");
    staging.setAutoRemove(false);
    return report;
}
} // namespace prepare

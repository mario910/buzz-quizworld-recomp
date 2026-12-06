// Native port of the production output of generate-geometry-phase3.py and of
// the geometry oracle generators it runs: only their *-original.inc outputs
// feed the build. Their private test oracles need captured game snapshots and
// stay with the Python tools.
#include "game_optimize.h"
#include "optimize_text.h"
#include <QFileInfo>
#include <map>
#include <tuple>

namespace prepare::opt {
namespace {
const QString PREFIX = "buzz_job_6eba_spu_func_";
const QString pin = "5368d1c2e3cdea0e6e3eb594e69cc7404b46980977aadbcbc3b5b9db6edff812";
using Pcs = std::set<int>;
using Functions = std::map<int, QString>;

QString name8(int pc) { return hex(pc, 8); }
QString fn(int pc) { return PREFIX + name8(pc); }
QString block(const QString &name) { return "(?ms)^void " + name + R"(\(spu_context\* ctx\) \{(.*?)^\})"; }

Functions functionsOf(const QString &source) {
    Functions out;
    for (const auto &match : finditer("(?ms)^void " + PREFIX + R"(([0-9A-F]+)\(spu_context\* ctx\) \{(.*?)^\})", source))
        out[match.captured(1).toInt(nullptr, 16)] = match.captured(2);
    return out;
}

const QString &body(const Functions &functions, int pc) {
    const auto found = functions.find(pc);
    require(found != functions.end(), "Missing reviewed geometry block " + hex(pc));
    return found->second;
}

// Python str.splitlines for the lift's LF text.
QStringList lines(const QString &text) {
    auto out = text.split('\n');
    if (!out.isEmpty() && out.last().isEmpty())
        out.removeLast();
    return out;
}

// geometry-ring-audit.py reachable_text.
QString ringReachable(const QString &text) {
    QStringList kept;
    for (const auto &line : lines(text)) {
        kept.append(line);
        if (!lstrip(line, " \t").startsWith("if ") &&
            (line.trimmed() == "SPU_RET(ctx);" || search(R"(g_spu_trampoline_fn = \w+; return;\s*(?:\})?\s*$)", line)))
            break;
    }
    return kept.join('\n');
}

// geometry-index-audit.py reachable_text and geometry-transform-audit.py reachable.
QString exitReachable(const QString &text) {
    QStringList kept;
    for (const auto &line : lines(text)) {
        kept.append(line);
        if (line.trimmed() == "SPU_RET(ctx);" ||
            search(R"(\A(?:\s*\{ ctx->pc = 0x[0-9A-F]+; g_spu_trampoline_fn = )" + PREFIX + R"([0-9A-F]+; return; \}\s*)\z)", line))
            break;
    }
    return kept.join('\n');
}

Pcs refs(const QString &text) {
    Pcs out;
    for (const auto &pc : findall(PREFIX + "([0-9A-F]+)", text))
        out.insert(pc.toInt(nullptr, 16));
    return out;
}

QString rename(const QString &text, const std::function<QString(int, const QString &)> &to) {
    return sub(PREFIX + "([0-9A-F]+)", [&](const Match &m) { return to(m.captured(1).toInt(nullptr, 16), m.captured(1)); }, text);
}

Pcs minus(const Pcs &a, const Pcs &b) {
    Pcs out;
    for (int pc : a)
        if (!b.count(pc))
            out.insert(pc);
    return out;
}

bool io(const QString &text) { return search(R"(\bspu_(?:wrch|rdch|rchcnt|stop|sync|dsync)\s*\()", text).has_value(); }

// geometry-conversion-audit.py source_graph: the 73 standard blocks.
Pcs conversionGraph(const Functions &functions) {
    const std::map<int, std::vector<int>> tables{{0x5604, {0xc4, 0x824, 0x15c, 0x42c}},
                                                 {0x445c, {0x1c, 0x274, 0x424, 0x740, 0x974, 0xb80, 0xe58}},
                                                 {0x4104, {0x68, 0x60, 0x58, 0x58}}};
    const std::map<int, int> computed{{0x5558, 0x5604}, {0x43d0, 0x445c}, {0x40d0, 0x4104}};
    Pcs seen;
    std::vector<int> todo{0x54e8};
    while (!todo.empty()) {
        const int pc = todo.back();
        todo.pop_back();
        if (seen.count(pc) || pc == 0x6158)
            continue;
        const auto live = ringReachable(body(functions, pc));
        require(!search(R"(\bspu_(wrch|rdch|rchcnt|stop|sync|dsync)\()", live), "New conversion I/O frontier");
        auto targets = refs(live);
        if (const auto base = computed.find(pc); base != computed.end())
            for (int offset : tables.at(base->second))
                targets.insert(base->second + offset);
        seen.insert(pc);
        for (int target : minus(targets, seen))
            todo.push_back(target);
    }
    for (int pc : {0x54e8, 0x5500, 0x5538, 0x5558, 0x5614, 0x5648, 0x56ac, 0x56c8, 0x5718, 0x5760, 0x5970, 0x5978,
                   0x5a30, 0x5d18, 0x5d20, 0x5e28, 0x6050, 0x6058})
        require(seen.count(pc) != 0, "Conversion inventory changed");
    require(seen.size() == 73, "Conversion inventory changed");
    return seen;
}

// geometry-input-audit.py source_graph: shared 93F0 and its six families.
Pcs inputGraph(const Functions &functions) {
    std::map<int, Pcs> edges;
    std::vector<int> todo{0x93f0};
    while (!todo.empty()) {
        const int pc = todo.back();
        todo.pop_back();
        if (edges.count(pc) || pc == 0x95dc)
            continue;
        const auto live = ringReachable(body(functions, pc));
        require(!search(R"(\bspu_(wrch|rdch|rchcnt|sync|dsync|stop)\()", live), "New input I/O frontier");
        auto targets = refs(live);
        if (pc == 0x9580)
            targets.insert({0x9700, 0xa8f8, 0xa6a8, 0xa390, 0x9e70, 0x97f8});
        edges[pc] = targets;
        todo.insert(todo.end(), targets.begin(), targets.end());
    }
    Pcs out;
    for (const auto &[pc, targets] : edges)
        out.insert(pc);
    const Pcs expected{0x93f0, 0x9408, 0x9498, 0x9518, 0x9580, 0x2760, 0x9700, 0x97a8, 0xa8f8, 0xaaf8, 0xab00, 0xa6a8,
                       0xa750, 0xa860, 0xa864, 0xa868, 0xa390, 0xa5d0, 0xa5d8, 0x9e70, 0xa170, 0x97f8, 0x9bb0};
    require(out == expected, "Input standard graph changed");
    return out;
}

QString declarations(const QString &prefix, const Pcs &pcs, const QString &storage = "static void ") {
    QStringList out;
    for (int pc : pcs)
        out.append(storage + prefix + name8(pc) + "(spu_context*);");
    return out.join('\n');
}

QString indexControl(const Functions &functions) {
    const Pcs errors{0x7d54, 0x7d7c, 0x7da4, 0x7dcc};
    const Pcs normal{0xaea0, 0xaee8, 0xaef8, 0xaf0c, 0x2738, 0x7390, 0x73a0, 0x7428, 0x74f0, 0x7640, 0x7730,
                     0x7770, 0x77d8, 0x77e8, 0x77f8, 0x7838, 0x78a8, 0x79a8, 0x79c8, 0x7a90, 0x7c20, 0x7cd0};
    // geometry-index-audit.py source_graph.
    Pcs seen;
    std::vector<int> todo{0xaea0};
    while (!todo.empty()) {
        const int pc = todo.back();
        todo.pop_back();
        if (seen.count(pc) || errors.count(pc))
            continue;
        const auto live = exitReachable(body(functions, pc));
        require(!io(live), "Unreviewed I/O in normal index block " + hex(pc));
        seen.insert(pc);
        for (int target : minus(refs(live), seen))
            todo.push_back(target);
    }
    require(seen == normal, "Unreviewed normal index graph");
    const QString prefix = "buzz_index_control_original_";
    Pcs all = normal;
    all.insert(errors.begin(), errors.end());
    auto output = declarations(prefix, all) + "\n";
    for (int pc : errors)
        output += "static void " + prefix + name8(pc) + "(spu_context*){fprintf(stderr,\"index control error " + hex(pc) +
                  " entered\\n\");abort();}\n";
    for (int pc : normal) {
        const auto text = rename(exitReachable(body(functions, pc)), [&](int to, const QString &) { return prefix + name8(to); });
        output += "static void " + prefix + name8(pc) + "(spu_context* ctx) {" + text + "}\n";
    }
    return output;
}

QString transformControl(const Functions &functions) {
    const Pcs normal{0x6608, 0x6618, 0x66b8, 0x66c8, 0x6744, 0x6790, 0x6958, 0x69b0, 0x69e8,
                     0x6b10, 0x6b18, 0x6dfc, 0x6e00, 0x6e08, 0x6ee0, 0x6ee8, 0x710c, 0x7110};
    // geometry-transform-audit.py source_graph.
    Pcs seen;
    std::vector<int> todo{0x6608};
    while (!todo.empty()) {
        const int pc = todo.back();
        todo.pop_back();
        if (seen.count(pc) || pc == 0x6188 || pc == 0x2738 || pc == 0xcc70)
            continue;
        const auto live = exitReachable(body(functions, pc));
        require(!io(live), "Unexpected transform control I/O");
        seen.insert(pc);
        for (int target : minus(refs(live), seen))
            todo.push_back(target);
    }
    require(seen == normal, "Transform graph changed");
    const auto selected = minus(normal, {0x6e08, 0x6ee0, 0x6ee8, 0x69e8, 0x6b10, 0x6b18});
    require(selected.size() == 12, "Transform graph changed");
    auto all = selected;
    all.insert({0x2738, 0xcc70, 0x6188, 0x6e08, 0x69e8});
    const QString prefix = "buzz_transform_control_original_";
    auto output = declarations(prefix, all) + "\n";
    output += "static void " + prefix + "00006188(spu_context* ctx){" + PREFIX + "00006188(ctx);}\n";
    for (int pc : {0x6e08, 0x69e8})
        output += "static void " + prefix + name8(pc) + "(spu_context* ctx){buzz_geometry_job_transform_reference_cull(ctx," + fn(pc) +
                  "," + PREFIX + "00006958," + prefix + "00006958);}\n";
    output += "static void " + prefix + "0000CC70(spu_context*){fprintf(stderr,\"transform reporting frontier entered\\n\");abort();}\n";
    auto bodies = selected;
    bodies.insert(0x2738);
    for (int pc : bodies) {
        const auto text = exitReachable(body(functions, pc));
        require(minus(refs(text), all).empty() && !search(R"(spu_(?:wrch|rdch|rchcnt|stop|sync|dsync)\s*\()", text),
                "Unreviewed transform effects/continuation");
        output += "static void " + prefix + name8(pc) + "(spu_context* ctx) {" +
                  rename(text, [&](int to, const QString &) { return prefix + name8(to); }) + "}\n";
    }
    return output;
}

// The storage output families: whole original bodies, two shared endpoints.
QString fieldOutput(const Functions &functions, const QString &kind, const Pcs &selected) {
    const Pcs endpoints{0x4610, 0x4618};
    Pcs targets;
    for (int pc : selected)
        for (int target : refs(body(functions, pc)))
            targets.insert(target);
    require(minus(targets, selected) == endpoints, "Unreviewed " + kind + " output frontier");
    const auto prefix = "buzz_" + kind + "_output_original_";
    auto output = declarations(prefix, selected) + "\n" + declarations(PREFIX, endpoints, "void ") + "\n";
    for (int pc : selected)
        output += "static void " + prefix + name8(pc) + "(spu_context* ctx) {" +
                  rename(body(functions, pc), [&](int to, const QString &digits) { return (selected.count(to) ? prefix : PREFIX) + digits; }) + "}\n";
    return output;
}

QString formatter(const Functions &functions, const Pcs &conversion) {
    Pcs pcs;
    for (int pc : conversion)
        if (0x4178 <= pc && pc < 0x54e8)
            pcs.insert(pc);
    require(pcs.size() == 46, "Formatter inventory changed");
    const QString prefix = "buzz_formatter_original_";
    auto output = declarations(prefix, pcs) + "\n";
    for (int pc : pcs)
        output += "static void " + prefix + name8(pc) + "(spu_context* ctx) {" +
                  rename(ringReachable(body(functions, pc)), [&](int to, const QString &) { return prefix + name8(to); }) + "}\n";
    output += "static void buzz_formatter_original_dispatch(spu_context* ctx){switch(ctx->pc){\n";
    QStringList cases;
    for (int pc : pcs)
        cases.append("case 0x" + hex(pc) + ":" + prefix + name8(pc) + "(ctx);return;");
    output += cases.join('\n');
    output += "\ndefault:buzz_geometry_job_native_fail(ctx,\"formatter reference escaped closed graph\");}}\n";
    output += R"(static void buzz_formatter_original_run(spu_context* ctx){
    const unsigned stack=ctx->gpr[1]._u32[0];buzz_formatter_original_00004178(ctx);
    for(unsigned steps=0;!(ctx->gpr[1]._u32[0]==stack && ctx->pc==ctx->gpr[0]._u32[0] &&
        g_spu_trampoline_fn==(ctx->host_depth?NULL:spu_indirect_branch));++steps){
        const buzz_geometry_job_fn next=g_spu_trampoline_fn;
        if(!next || steps>=1048576)buzz_geometry_job_native_fail(ctx,"formatter reference frontier");
        g_spu_trampoline_fn=NULL;if(next==spu_indirect_branch)buzz_formatter_original_dispatch(ctx);else next(ctx);
    }
}
)";
    return output;
}

QString conversionControl(const Functions &functions, const Pcs &pcs) {
    const QString prefix = "buzz_conversion_original_";
    auto withReport = pcs;
    withReport.insert(0x6158);
    QString output = "static void buzz_conversion_original_dispatch(spu_context*);\nstatic void buzz_conversion_original_drain(spu_context*,uint32_t);\n";
    output += declarations(prefix, withReport) + "\n";
    output += "static void " + prefix + "00006158(spu_context* ctx){buzz_geometry_job_native_fail(ctx,\"conversion reference reporting frontier\");}\n";
    for (int pc : pcs) {
        auto text = rename(ringReachable(body(functions, pc)), [&](int to, const QString &) { return prefix + name8(to); });
        text = replace(text, "spu_drain_call(", "buzz_conversion_original_drain(");
        // Unaudited callbacks must never be invoked by the cloned reference.
        text = replace(text, "spu_indirect_branch(ctx);", "buzz_geometry_job_native_fail(ctx,\"conversion reference custom callback\");");
        output += "static void " + prefix + name8(pc) + "(spu_context* ctx) {" + text + "}\n";
    }
    output += "static void buzz_conversion_original_dispatch(spu_context* ctx){switch(ctx->pc){\n";
    QStringList cases;
    for (int pc : withReport)
        cases.append("case 0x" + hex(pc) + ":" + prefix + name8(pc) + "(ctx);return;");
    output += cases.join('\n');
    output += "\ndefault:buzz_geometry_job_native_fail(ctx,\"conversion reference escaped closed graph\");}}\n";
    output += R"(static void buzz_conversion_original_drain(spu_context* ctx,uint32_t link){
    for(unsigned steps=0;!(ctx->pc==link && (!g_spu_trampoline_fn || g_spu_trampoline_fn==spu_indirect_branch));++steps){
        const buzz_geometry_job_fn next=g_spu_trampoline_fn;
        if(!next || steps>=1048576)buzz_geometry_job_native_fail(ctx,"conversion reference synchronous frontier");
        g_spu_trampoline_fn=NULL;if(next==spu_indirect_branch)buzz_conversion_original_dispatch(ctx);else next(ctx);
    }g_spu_trampoline_fn=NULL;
}
static void buzz_conversion_original_run(spu_context* ctx){
    const unsigned stack=ctx->gpr[1]._u32[0];buzz_conversion_original_000054E8(ctx);
    for(unsigned steps=0;!(ctx->gpr[1]._u32[0]==stack && ctx->pc==ctx->gpr[0]._u32[0] &&
        g_spu_trampoline_fn==(ctx->host_depth?NULL:spu_indirect_branch));++steps){
        const buzz_geometry_job_fn next=g_spu_trampoline_fn;
        if(!next || steps>=1048576)buzz_geometry_job_native_fail(ctx,"conversion reference root frontier");
        g_spu_trampoline_fn=NULL;if(next==spu_indirect_branch)buzz_conversion_original_dispatch(ctx);else next(ctx);
    }
}
)";
    return output;
}

// Built-in output (5648 endpoint) and input (9498 endpoint) families.
QString builtin(const Functions &reachable, const QString &prefix, const Pcs &selected, int endpoint, const QString &space) {
    Pcs targets;
    for (int pc : selected)
        for (int target : refs(body(reachable, pc)))
            targets.insert(target);
    require(minus(targets, selected) == Pcs{endpoint}, "Unreviewed built-in frontier");
    QStringList out{declarations(prefix, selected), "void " + fn(endpoint) + "(spu_context*);"};
    for (int pc : selected)
        out.append("static void " + prefix + name8(pc) + "(spu_context* ctx)" + space + "{" +
                   rename(body(reachable, pc), [&](int to, const QString &digits) { return (selected.count(to) ? prefix : PREFIX) + digits; }) + "}");
    return out.join('\n') + "\n";
}

QString inputControl(const Functions &reachable) {
    const auto pcs = inputGraph(reachable);
    const QString prefix = "buzz_input_original_";
    auto withCustom = pcs;
    withCustom.insert(0x95dc);
    QStringList out{"static void buzz_input_original_dispatch(spu_context*);", "static void buzz_input_original_drain(spu_context*,uint32_t);",
                    declarations(prefix, withCustom)};
    out.append("static void " + prefix + "000095DC(spu_context* c){buzz_geometry_job_native_fail(c,\"input reference custom frontier\");}");
    for (int pc : pcs) {
        auto text = rename(body(reachable, pc), [&](int to, const QString &) { return prefix + name8(to); });
        out.append("static void " + prefix + name8(pc) + "(spu_context* ctx){" + replace(text, "spu_drain_call(", "buzz_input_original_drain(") + "}");
    }
    out.append("static void buzz_input_original_dispatch(spu_context* c){switch(c->pc){");
    for (int pc : withCustom)
        out.append("case 0x" + hex(pc) + ":" + prefix + name8(pc) + "(c);return;");
    out.append("default:buzz_geometry_job_native_fail(c,\"input reference escaped closed graph\");}}");
    out.append(R"(static void buzz_input_original_drain(spu_context* c,uint32_t link){
 for(unsigned steps=0;!(c->pc==link && (!g_spu_trampoline_fn || g_spu_trampoline_fn==spu_indirect_branch));++steps){
  const buzz_geometry_job_fn next=g_spu_trampoline_fn;if(!next || steps>=1048576)buzz_geometry_job_native_fail(c,"input reference synchronous frontier");
  g_spu_trampoline_fn=NULL;if(next==spu_indirect_branch)buzz_input_original_dispatch(c);else next(c);
 }g_spu_trampoline_fn=NULL;
}
static void buzz_input_original_run(spu_context* c){
 const unsigned stack=c->gpr[1]._u32[0];buzz_input_original_000093F0(c);
 for(unsigned steps=0;!(c->gpr[1]._u32[0]==stack && c->pc==c->gpr[0]._u32[0] && g_spu_trampoline_fn==(c->host_depth?NULL:spu_indirect_branch));++steps){
  const buzz_geometry_job_fn next=g_spu_trampoline_fn;if(!next || steps>=1048576)buzz_geometry_job_native_fail(c,"input reference root frontier");
  g_spu_trampoline_fn=NULL;if(next==spu_indirect_branch)buzz_input_original_dispatch(c);else next(c);
 }
})");
    return out.join('\n') + "\n";
}

// The *-original.inc contents in the order phase 3 inlines them.
QString originals(const QString &lift) {
    const auto functions = functionsOf(lift);
    Functions reachable;
    for (const auto &[pc, text] : functions)
        reachable[pc] = ringReachable(text);
    const auto conversion = conversionGraph(functions);
    QStringList parts{indexControl(functions), transformControl(functions),
                      fieldOutput(functions, "float", {0x46d0, 0x46fc, 0x4750, 0x47f0, 0x4808}),
                      fieldOutput(functions, "half", {0x4880, 0x48b0, 0x492c, 0x497c, 0x4988, 0x4a9c, 0x4ab0}),
                      fieldOutput(functions, "cmp", {0x4fdc, 0x5008, 0x50c8, 0x51c8, 0x51e0}),
                      fieldOutput(functions, "snorm", {0x4478, 0x44a8, 0x4538, 0x4600, 0x4630}),
                      fieldOutput(functions, "unorm", {0x4b9c, 0x4bc8, 0x4c50, 0x4d18, 0x4d30}),
                      fieldOutput(functions, "u8_integer", {0x52b4, 0x52e0, 0x5368, 0x5430, 0x5448}),
                      fieldOutput(functions, "i16", {0x4dd0, 0x4e00, 0x4e80, 0x4f3c, 0x4f50}),
                      formatter(functions, conversion), conversionControl(functions, conversion)};
    const std::pair<QString, Pcs> outputs[] = {{"builtin_float3", {0x56c8, 0x5718}}, {"builtin20", {0x5e28, 0x6050, 0x6058}},
                                               {"builtin24", {0x5760, 0x5970, 0x5978}}, {"builtin24_cmp", {0x5a30, 0x5d18, 0x5d20}}};
    for (const auto &[kind, selected] : outputs)
        parts.append(builtin(reachable, "buzz_" + kind + "_output_original_", selected, 0x5648, " "));
    parts.append(inputControl(reachable));
    const std::pair<QString, Pcs> inputs[] = {{"builtin20", {0xa8f8, 0xaaf8, 0xab00}}, {"builtin24", {0xa6a8, 0xa750, 0xa860, 0xa864, 0xa868}},
                                              {"builtin24_cmp", {0xa390, 0xa5d0, 0xa5d8}}, {"builtin12", {0x9e70, 0xa170}},
                                              {"builtin15", {0x97f8, 0x9bb0}}};
    for (const auto &[kind, selected] : inputs)
        parts.append(builtin(reachable, "buzz_" + kind + "_input_original_", selected, 0x9498, ""));
    QString support;
    for (const auto &part : parts)
        support += part + "\n";
    return support;
}

// Replace the one reviewed function NAME with make(body).
QString wrap(const QString &source, const QString &name, const QString &error, const std::function<QString(const QString &)> &make) {
    const auto matches = finditer(block(name), source);
    require(matches.size() == 1, error);
    const auto &m = matches.front();
    return source.left(m.capturedStart()) + make(m.captured(1)) + source.mid(m.capturedEnd());
}

// The common shape: keep the original as NAME_<kept> and call the job hook.
QString hook(const QString &source, int pc, const QString &error, const QString &kept, const QString &call, const QString &library = {}) {
    const auto name = fn(pc);
    return wrap(source, name, error, [&](const QString &text) {
        return library + "static void " + name + "_" + kept + "(spu_context* ctx) {" + text + "}\n" + "void " + name + "(spu_context* ctx) { " + call + " }";
    });
}

QString list(std::initializer_list<int> pcs, const QString &separator) {
    QStringList out;
    for (int pc : pcs)
        out.append(fn(pc));
    return out.join(separator);
}

QString guardCustomCallbacks(QString source) {
    // 5614's custom conversion callback is a synchronous call, not a queued
    // branch: never let it enter an unrecorded interpreter from the shadow.
    int made = 0;
    source = sub(R"(\bspu_indirect_branch\(ctx\))", "buzz_geometry_job_indirect_call(ctx)", source, 0, &made);
    require(made == 1, "Unreviewed direct conversion callback sites");
    // Custom stride and input callbacks: mark their boundaries.
    for (const auto &[pc, marker] : {std::pair<int, QString>{0x4114, "        ctx->pc = ctx->gpr[5]._u32[0];"},
                                     std::pair<int, QString>{0x95dc, "        SPU_RET_REG(ctx, 12);"}}) {
        const auto match = search(block(fn(pc)), source);
        require(match && count(match->captured(1), marker) == 1, "Unreviewed custom callback boundary " + hex(pc));
        const auto text = replace(match->captured(1), marker, "        buzz_geometry_job_callback_boundary(ctx);\n" + marker, 1);
        source = source.left(match->capturedStart(1)) + text + source.mid(match->capturedEnd(1));
    }
    return source;
}

QString wrapDriverIo(QString source) {
    for (const auto &[before, after] : {std::pair<QString, QString>{"spu_wrch", "buzz_geometry_job_wrch"},
                                        std::pair<QString, QString>{"spu_rdch", "buzz_geometry_job_rdch"},
                                        std::pair<QString, QString>{"spu_rchcnt", "buzz_geometry_job_rchcnt"}}) {
        int made = 0;
        source = sub("\\b" + before + "\\(", after + "(", source, 0, &made);
        require(made != 0, "Missing channel sites: " + before);
    }
    source = sub(R"(\bSPU_IB_DISPATCH\b)", "buzz_geometry_job_indirect", source);
    source = replace(source, "g_spu_trampoline_fn = spu_indirect_branch;", "g_spu_trampoline_fn = buzz_geometry_job_indirect_target(ctx);");
    return guardCustomCallbacks(source);
}
} // namespace

QString geometryPhase3(const Workspace &w, bool hostArm64) {
    const auto lift = liftBytes(w.root + "/port/spu/buzz_job_6eba/spu_recomp.c");
    require(sha256(lift) == pin, "Unreviewed image-41 lift");
    const auto parent = geometryPhase2(w, hostArm64);
    auto source = readText(parent);
    require(source.contains("#define BUZZ_GEOMETRY_IMPLEMENTED_MASK 6015"), "Expected all eleven validated phase-2 groups");
    const auto support = originals(QString::fromUtf8(lift));

    const std::tuple<int, int, QString> builtinOutputs[] = {
        {0, 0x56c8, "builtin_float3"}, {1, 0x5e28, "builtin20"}, {2, 0x5760, "builtin24"}, {3, 0x5a30, "builtin24_cmp"}};
    for (const auto &[format, root, kind] : builtinOutputs)
        source = hook(source, root, "Expected one pinned builtin output root", "fallback",
                      QString("buzz_geometry_job_builtin_output(ctx, %1_fallback, buzz_%2_output_original_%3, %4, %5);")
                          .arg(fn(root), kind, name8(root), fn(0x5648)).arg(format));
    const std::tuple<int, int, QString> builtinInputs[] = {
        {1, 0xa8f8, "builtin20"}, {2, 0xa6a8, "builtin24"}, {3, 0xa390, "builtin24_cmp"}, {4, 0x9e70, "builtin12"}, {5, 0x97f8, "builtin15"}};
    for (const auto &[format, root, kind] : builtinInputs)
        source = hook(source, root, "Expected one pinned builtin input root", "fallback",
                      QString("buzz_geometry_job_builtin_input(ctx, %1_fallback, buzz_%2_input_original_%3, %4, %5);")
                          .arg(fn(root), kind, name8(root), fn(0x9498)).arg(format));
    auto name = fn(0x54e8);
    source = hook(source, 0x54e8, "Expected one pinned conversion-control root", "fallback",
                  "buzz_geometry_job_conversion_control(ctx, " + name + "_fallback, buzz_conversion_original_run, " + fn(0x4178) + ", &" + name + "_builtins);",
                  "static const buzz_geometry_builtin_output_functions " + name + "_builtins = {{" + list({0x56c8, 0x5e28, 0x5760, 0x5a30}, ", ") +
                      "}, " + fn(0x5648) + "};\n");
    name = fn(0x4178);
    source = hook(source, 0x4178, "Expected one pinned shared formatter root", "fallback",
                  "buzz_geometry_job_formatter(ctx, " + name + "_fallback, buzz_formatter_original_run, &" + name + "_library);",
                  "static const buzz_geometry_formatter_functions " + name + "_library = {{" +
                      list({0x4478, 0x46d0, 0x4880, 0x4b9c, 0x4dd0, 0x4fdc, 0x52b4}, ", ") + "}, " + fn(0x4610) + ", " + fn(0x4618) + "};\n");
    const std::tuple<int, QString, QString> fields[] = {{0x4dd0, "i16_output", "I16-output"},
                                                        {0x52b4, "u8_integer_output", "U8 integer-output"},
                                                        {0x4b9c, "unorm_output", "UNORM-output"},
                                                        {0x4478, "snorm_output", "SNORM-output"},
                                                        {0x4fdc, "cmp_output", "CMP-output"},
                                                        {0x4880, "half_output", "half-output"},
                                                        {0x46d0, "float_output", "float-output"}};
    for (const auto &[pc, kind, label] : fields)
        source = hook(source, pc, "Expected one pinned " + label + " root", "fallback",
                      "buzz_geometry_job_" + kind + "(ctx, " + fn(pc) + "_fallback, buzz_" + kind + "_original_" + name8(pc) + ", " + fn(0x4610) +
                          ", " + fn(0x4618) + ");");
    name = fn(0x37c0);
    source = wrap(source, name, "Expected one pinned allocator root", [&](const QString &text) {
        return "static void " + name + "_reference(spu_context* ctx) {" + text + "}\n" + "static const buzz_geometry_ring_functions " + name +
               "_library = {" + list({0x38d0, 0x3dd0, 0x4078}, ",") + "};\n" + "void " + name + "(spu_context* ctx) { buzz_geometry_job_ring(ctx, " +
               name + "_reference, &" + name + "_library); }";
    });
    source = hook(source, 0x69e8, "Expected one pinned alternate cull entry", "reference",
                  "buzz_geometry_job_alternate_cull(ctx, " + fn(0x69e8) + "_reference, " + fn(0x6958) + ");");
    name = fn(0x6608);
    source = wrap(source, name, "Expected one pinned enclosing transform root", [&](const QString &text) {
        return "static void " + name + "_fallback(spu_context* ctx) {" + text + "}\n" + "static const buzz_geometry_transform_functions " + name +
               "_library = {" + list({0x6188, 0x6e08, 0x69e8, 0x6958, 0x66c8}, ",") + "};\n" + "void " + name +
               "(spu_context* ctx) { buzz_geometry_job_transform_control(ctx, " + name + "_fallback, buzz_transform_control_original_00006608, &" + name +
               "_library); }";
    });
    source = hook(source, 0x6188, "Expected one pinned vertex-preparation entry", "reference",
                  "buzz_geometry_job_vertex_prepare(ctx, " + fn(0x6188) + "_reference, " + fn(0x63e0) + ");");
    source = hook(source, 0x6958, "Expected one pinned transform-finalization root", "reference",
                  "buzz_geometry_job_transform_finish(ctx, " + fn(0x6958) + "_reference);");
    name = fn(0xaea0);
    source = wrap(source, name, "Expected one pinned index-controller root", [&](const QString &text) {
        return "static void " + name + "_fallback(spu_context* ctx) {" + text + "}\n" + "static const buzz_geometry_index_functions " + name +
               "_library = {" + list({0x74f0, 0x7730, 0x77f8, 0x7838, 0x79a8, 0x7a90, 0x2738}, ",") + "};\n" + "void " + name +
               "(spu_context* ctx) { buzz_geometry_job_index_control(ctx, " + name + "_fallback, buzz_index_control_original_0000AEA0, &" + name +
               "_library); }";
    });
    name = fn(0x7a90);
    {
        const auto pattern = "(?m)^void " + name + R"(\(spu_context\* ctx\) \{([^\n]*)\}[ \t]*$)";
        const auto matches = finditer(pattern, source);
        require(matches.size() == 1 && matches.front().captured(1).contains("buzz_geometry_run"),
                "Expected one pinned single-line phase-2 triangle wrapper");
        const auto &m = matches.front();
        source = source.left(m.capturedStart()) + "static void " + name + "_phase2(spu_context* ctx) {" + m.captured(1) + "}\n" + "void " + name +
                 "(spu_context* ctx) { buzz_geometry_job_index_triangles(ctx, " + name + "_phase2, " + name + "_reference, " + fn(0x2738) + "); }" +
                 source.mid(m.capturedEnd());
    }
    source = hook(source, 0x79a8, "Expected one pinned complete command-relocation entry", "reference",
                  "buzz_geometry_job_index_relocate(ctx, " + fn(0x79a8) + "_reference, " + fn(0x7a90) + ");");
    source = hook(source, 0x7838, "Expected one pinned full index-expansion entry", "reference",
                  "buzz_geometry_job_index_expand(ctx, " + fn(0x7838) + "_reference, " + fn(0x79a8) + ", " + fn(0x7dcc) + ");");
    source = hook(source, 0x74f0, "Expected one pinned index-unpack entry", "reference",
                  "buzz_geometry_job_index_unpack(ctx, " + fn(0x74f0) + "_reference, " + fn(0x7730) + ", " + fn(0x77f8) + ");");
    source = hook(source, 0x7730, "Expected one pinned index-delta entry", "reference",
                  "buzz_geometry_job_index_deltas(ctx, " + fn(0x7730) + "_reference, " + fn(0x77f8) + ");");
    source = wrapDriverIo(source);

    // Original interrupt thunks branch to r2+8, sometimes a lexical suffix the
    // lift's entry table omits. Compile those exact suffixes too.
    const std::tuple<int, int, QString> interiors[] = {{0xde8, 0xde0, "        ctx->gpr[6] = spu_ilhu"},
                                                       {0xee8, 0xee0, "        ctx->gpr[47] = spu_ila"},
                                                       {0xf48, 0xf40, "        ctx->gpr[81] = spu_il"},
                                                       {0x111c, 0x1114, "        ctx->gpr[11] = spu_il"},
                                                       {0x1240, 0x1238, "        { ctx->pc = 0x1160"},
                                                       {0x12c0, 0x12b8, "        { ctx->pc = 0x1018"}};
    QString extraFunctions, extraTable;
    for (const auto &[pc, parentPc, marker] : interiors) {
        const auto match = search(block(fn(parentPc)), source);
        require(match && count(match->captured(1), marker) == 1, "Unreviewed list/blend interior " + hex(pc));
        const auto text = match->captured(1);
        const auto suffix = text.mid(text.indexOf(marker));
        const auto extra = fn(pc);
        require(!search("\\bvoid " + extra + "\\(", source), "Duplicate interior " + hex(pc));
        extraFunctions += "static void " + extra + "(spu_context* ctx) {\n" + suffix + "}\n";
        extraTable += "    { 0x" + name8(pc) + "u, " + extra + ", \"" + extra + "\" },\n";
    }
    const QString tableMarker = "static const spu_func_entry spu_function_table[] = {";
    require(count(source, tableMarker) == 1, "Unreviewed image-41 function table");
    source = replace(source, tableMarker, extraFunctions + "\n" + tableMarker + "\n" + extraTable, 1);

    name = fn(0xbf8);
    source = wrap(source, name, "Expected one pinned list/blend root", [&](const QString &text) {
        return "static const buzz_geometry_blend_list_functions " + name + "_library = {" + list({0x7118, 0x7df8, 0x2780, 0x2c00, 0xd04}, ", ") +
               "};\n" + "static void " + name + "_reference(spu_context* ctx) {" + text + "}\n" + "void " + name +
               "(spu_context* ctx) { buzz_geometry_job_blend_lists(ctx, " + name + "_reference, &" + name + "_library); }";
    });
    for (const auto &[pc, kind] : {std::pair<int, QString>{0x32c8, "prepare_commands"}, std::pair<int, QString>{0x27a0, "publish_commands"}})
        source = hook(source, pc, "Expected one pinned command entry", "reference", "buzz_geometry_job_" + kind + "(ctx, " + fn(pc) + "_reference);");
    source = hook(source, 0x7118, "Expected one pinned run-list root", "reference",
                  "buzz_geometry_job_run_lists(ctx, " + fn(0x7118) + "_reference, " + fn(0x7298) + ");");
    for (const auto &[pc, reset] : {std::pair<int, int>{0x20, 1}, std::pair<int, int>{0x100, 0}})
        source = hook(source, pc, "Expected one pinned binding/reset entry", "reference",
                      QString("buzz_geometry_job_command_bindings(ctx, %1_reference, %2);").arg(fn(pc)).arg(reset));
    for (const auto &[pc, kind] : {std::pair<int, QString>{0x2e8, "emit_position"}, std::pair<int, QString>{0x12f0, "emit_full"}}) {
        name = fn(pc);
        source = wrap(source, name, "Expected one pinned command emitter entry", [&](const QString &text) {
            return "static const buzz_geometry_command_functions " + name + "_library = {" + list({0x32c8, 0x100, 0x20, 0x27a0}, ", ") + "};\n" +
                   "static void " + name + "_reference(spu_context* ctx) {" + text + "}\n" + "void " + name + "(spu_context* ctx) { buzz_geometry_job_" +
                   kind + "(ctx, " + name + "_reference, &" + name + "_library); }";
        });
    }
    int streams = 0;
    for (int pc : {0xbd4c, 0xbe20, 0xbf7c})
        source = hook(source, pc, "Expected one pinned skin direction entry", "reference",
                      QString("buzz_geometry_job_skin_directions(ctx, %1_reference, %2, %3);").arg(fn(pc), fn(0xb868)).arg(++streams));
    name = fn(0xb880);
    source = wrap(source, name, "Expected one pinned phase-2 weighted skin entry", [&](const QString &text) {
        return "static void " + name + "_phase2(spu_context* ctx) {" + text + "}\n" + "void " + name +
               "(spu_context* ctx) { buzz_geometry_job_weighted_skin(ctx, " + name + "_phase2, " + name + "_reference, " + fn(0xb4c0) + ", " +
               fn(0xbb58) + "); }";
    });
    streams = 0;
    for (int pc : {0xc14c, 0xc280, 0xb5a0})
        source = hook(source, pc, "Expected one pinned normalized direction root", "reference",
                      QString("buzz_geometry_job_skin_normalized(ctx, %1_reference, %2, %3);").arg(fn(pc), fn(0xb868)).arg(++streams));
    source = hook(source, 0xbb58, "Expected one pinned cofactor data root", "reference",
                  "buzz_geometry_job_skin_cofactor(ctx, " + fn(0xbb58) + "_reference, " + fn(0xb4c0) + ");");
    // Separate the retained rigid data suffix from B348's native clamp/branch.
    const auto rigid = fn(0xb348);
    const auto rigidMatch = search(block(rigid), source);
    const QString rigidMarker = "        ctx->gpr[27] = spu_ilhu(0x8000);";
    require(rigidMatch && count(rigidMatch->captured(1), rigidMarker) == 1, "Unreviewed rigid data suffix");
    const auto rigidText = rigidMatch->captured(1);
    const auto rigidSuffix = rigidText.mid(rigidText.indexOf(rigidMarker));
    const auto rigidPrefix = rigidText.left(rigidText.indexOf(rigidMarker));
    source = source.left(rigidMatch->capturedStart()) + "void " + rigid + "(spu_context* ctx) {" + rigidPrefix + "        " + rigid + "_data(ctx);\n}" +
             source.mid(rigidMatch->capturedEnd());
    name = fn(0xaf18);
    source = wrap(source, name, "Expected one pinned AF18 root", [&](const QString &text) {
        return "static void " + rigid + "_data_reference(spu_context* ctx) {" + rigidSuffix + "}\n" + "static void " + rigid +
               "_data(spu_context* ctx) { buzz_geometry_job_rigid_skin(ctx, " + rigid + "_data_reference, " + fn(0xb4c0) + ", " + fn(0xbb58) + "); }\n" +
               "static const buzz_geometry_skin_flow_functions " + name + "_library = {" +
               list({0x2750, 0x2778, 0x2780, 0x2790, 0x2738, 0xb880}, ", ") + ", " + rigid + "_data, {" +
               list({0xbd4c, 0xbe20, 0xbf7c, 0xc14c, 0xc280, 0xb5a0}, ", ") + "}, " + fn(0xb4c0) + ", " + fn(0xb868) + "};\n" + "static void " + name +
               "_reference(spu_context* ctx) {" + text + "}\n" + "void " + name + "(spu_context* ctx) { buzz_geometry_job_skin_flow(ctx, " + name +
               "_reference, &" + name + "_library); }";
    });
    name = fn(0x9f8);
    source = wrap(source, name, "Expected one pinned skin/rigid controller", [&](const QString &text) {
        return "static const buzz_geometry_skin_dispatch_functions " + name + "_library = {" +
               list({0x2750, 0x2778, 0x2780, 0xc518, 0x2c00, 0xaf18}, ", ") + "};\n" + "static void " + name + "_reference(spu_context* ctx) {" + text +
               "}\n" + "void " + name + "(spu_context* ctx) { buzz_geometry_job_skin_dispatch(ctx, " + name + "_reference, &" + name + "_library); }";
    });
    const auto stream = fn(0x93f0);
    source = wrap(source, stream, "Expected one pinned attribute stream entry", [&](const QString &text) {
        return "static const buzz_geometry_builtin_input_functions " + stream + "_builtins = {{" +
               list({0xa8f8, 0xa6a8, 0xa390, 0x9e70, 0x97f8}, ", ") + "}, " + fn(0x9498) + "};\n" + "static void " + stream +
               "_reference(spu_context* ctx) {" + text + "}\n" + "void " + stream + "(spu_context* ctx) { buzz_geometry_job_input_control(ctx, " +
               stream + "_reference, buzz_input_original_run, " + fn(0x7df8) + ", &" + stream + "_builtins); }";
    });
    name = fn(0xac68);
    source = wrap(source, name, "Expected one pinned attribute root", [&](const QString &text) {
        return "static const buzz_geometry_attribute_functions " + name + "_library = {" + stream + ", " + fn(0x40c8) + "};\n" + "static void " +
               name + "_reference(spu_context* ctx) {" + text + "}\n" + "void " + name + "(spu_context* ctx) { buzz_geometry_job_decode_attributes(ctx, " +
               name + "_reference, &" + name + "_library); }";
    });
    const std::tuple<int, QString, QString> codecs[] = {{0x89b0, "color", "U8 color codec"},
                                                        {0x9114, "unit_vectors", "unit-vector codec"},
                                                        {0x8378, "half_stream", "half-stream codec"},
                                                        {0x87cc, "float32_stream", "float32-stream codec"},
                                                        {0x9058, "fixed_stream", "fixed-stream codec"},
                                                        {0x85e8, "snorm_stream", "snorm-stream codec"},
                                                        {0x8b94, "i16_stream", "i16-stream codec"},
                                                        {0x8d34, "cmp_stream", "cmp-stream codec"},
                                                        {0x8ea8, "u8_integer_stream", "u8_integer-stream codec"}};
    for (const auto &[pc, kind, label] : codecs)
        source = hook(source, pc, "Expected one pinned " + label + " entry", "reference",
                      "buzz_geometry_job_decode_" + kind + "(ctx, " + fn(pc) + "_reference, " + fn(0x83c8) + ");");
    source = hook(source, 0xc750, "Expected one pinned weighted-scatter root", "reference",
                  "buzz_geometry_job_blend_scatter(ctx, " + fn(0xc750) + "_reference, " + fn(0xc7a8) + ");");
    name = fn(0x7df8);
    source = wrap(source, name, "Expected one pinned descriptor decoder entry", [&](const QString &text) {
        return "static const buzz_geometry_descriptor_functions " + name + "_library = {{" +
               list({0x85e8, 0x87cc, 0x8378, 0x89b0, 0x8b94, 0x8d34, 0x8ea8, 0x9058, 0x9114}, ", ") + "}, " + fn(0xc750) + ", " + fn(0x83c8) +
               ", buzz_geometry_job_descriptor_dispatched};\n" + "static void " + name + "_reference(spu_context* ctx) {" + text + "}\n" + "void " +
               name + "(spu_context* ctx) { buzz_geometry_job_decode_descriptors(ctx, " + name + "_reference, &" + name + "_library); }";
    });
    // wrap_driver: retain the public library wrappers and their switches.
    name = fn(0x1c18);
    source = wrap(source, name, "Expected one pinned whole-driver root", [&](const QString &text) {
        const auto library = list({0xac68, 0xbf8, 0x9f8, 0xaea0, 0x6608, 0x2b80, 0x37c0, 0x2dc0, 0x54e8, 0x35f0, 0x12f0, 0x2e8, 0x32c8, 0x27a0}, ", ");
        return "static const buzz_geometry_job_functions " + name + "_library = {" + library + "};\n" + "static void " + name +
               "_native(spu_context* ctx) { buzz_geometry_job_native_start(ctx, &" + name + "_library); }\n" + "static void " + name +
               "_reference(spu_context* ctx) {" + text + "}\n" + "void " + name + "(spu_context* ctx) { buzz_geometry_job_run(ctx, " + name +
               "_reference, " + name + "_native, buzz_geometry_job_native_eligible); }";
    });
    QString driver = "#include \"native_geometry_job.h\"\n";
    driver += "#define BUZZ_GEOMETRY_JOB_AUDIT_AVAILABLE 1\n#define BUZZ_GEOMETRY_JOB_NATIVE_SETUP_AVAILABLE 1\n#define BUZZ_GEOMETRY_JOB_DRIVER_ABI 48\n";
    source = replace(source, "#include \"spu_helpers.h\"", "#include \"spu_helpers.h\"\n" + driver + support, 1);
    if (hostArm64)
        source = "#define BUZZ_GEOMETRY_LS_DRIVER 1\n#define BUZZ_GEOMETRY_HOST_NEON 1\n" + source;
    const auto out = w.root + (hostArm64 ? "/analysis/native-geometry/phase3-host-arm64" : "/analysis/native-geometry/phase3");
    writeText(out + "/spu_recomp.c", source);
    copyFile(QFileInfo(parent).absolutePath() + "/spu_recomp.h", out + "/spu_recomp.h");
    return out + "/spu_recomp.c";
}
} // namespace prepare::opt

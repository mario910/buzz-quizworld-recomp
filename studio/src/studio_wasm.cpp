#include "pack_codec.h"
#define COMPILING_WASM_RUNTIME_API 1
#include <wasm_export.h>
#include <mutex>
#include <memory>

namespace studio::mods {
namespace {
using pack::fail;
// Check the embedding policy before instantiation (including implicit startup).
// WAMR separately validates types, code, sections and memory references.
struct Reader {
    const unsigned char *p, *end;
    unsigned byte() {
        if (p == end) fail("Truncated WASM");
        return *p++;
    }
    unsigned number() {
        unsigned n = 0;
        for (unsigned shift=0; shift<=28; shift+=7) {
            unsigned x = byte();
            if (shift == 28 && x > 15) break;
            n |= (x & 127) << shift;
            if (!(x & 128)) return n;
        }
        fail("Invalid WASM integer");
    }
    Reader slice() {
        unsigned n = number();
        if (n > size_t(end-p)) fail("Invalid WASM section");
        p += n;
        return {p-n,p};
    }
};
void policy(const QByteArray &b) {
    if (b.size()<8 || memcmp(b.constData(), "\0asm\1\0\0\0",8))
        fail("Expected WASM 1 module");
    auto data = reinterpret_cast<const unsigned char *>(b.constData());
    Reader file{data+8,data+b.size()};
    bool memory=false;
    while (file.p!=file.end) {
        auto id=file.byte();
        auto s=file.slice();
        if (id==2 || id==8) fail("WASM imports and start functions are disabled");
        if (id==4) {
            if (s.number()!=1 || s.byte()!=0x70 || s.number()!=1 ||
                s.number()>4096 || s.number()>4096) fail("Invalid WASM table");
        }
        if (id==5) {
            if (s.number()!=1 || s.number()!=1 || s.number()>1024 || s.number()>1024)
                fail("WASM needs a bounded memory up to 64 MiB");
            memory=true;
        }
        if (id==7) {
            auto n=s.number();
            if (n>2) fail("Unexpected WASM exports");
            while (n--) {
                auto name=s.slice();
                auto key=QByteArray::fromRawData(reinterpret_cast<const char*>(name.p),name.end-name.p);
                unsigned kind=s.byte();
                if (!((key=="buzz_run" && kind==0) || (key=="memory" && kind==2)))
                    fail("Invalid WASM export");
                s.number();
            }
        }
    }
    if (!memory) fail("Missing WASM memory");
}
}
QByteArray runWasm(QByteArray module, const QByteArray &input) {
    policy(module);
    static std::mutex guard;
    std::lock_guard<std::mutex> lock(guard);
    static const bool ready=wasm_runtime_init();
    if (!ready) fail("WASM init failed");
    struct Thread {
        bool own=!wasm_runtime_thread_env_inited();
        Thread() { if (own && !wasm_runtime_init_thread_env()) fail("WASM thread init failed"); }
        ~Thread() { if (own) wasm_runtime_destroy_thread_env(); }
    } thread;
    char error[256]={};
    auto unload=wasm_runtime_unload;
    std::unique_ptr<std::remove_pointer_t<wasm_module_t>,decltype(unload)> mod(
        wasm_runtime_load(reinterpret_cast<uint8_t*>(module.data()),uint32_t(module.size()),error,sizeof error),unload);
    if (!mod) fail(QString::fromUtf8(error));
    auto release=wasm_runtime_deinstantiate;
    std::unique_ptr<std::remove_pointer_t<wasm_module_inst_t>,decltype(release)> inst(
        wasm_runtime_instantiate(mod.get(),256*1024,0,error,sizeof error),release);
    if (!inst) fail(QString::fromUtf8(error));
    auto vm=inst.get();
    auto fn=wasm_runtime_lookup_function(vm,"buzz_run");
    if (!fn || wasm_func_get_param_count(fn,vm)!=1 || wasm_func_get_result_count(fn,vm)!=1)
        fail("Expected buzz_run(i32) -> i64");
    wasm_valkind_t param,result;
    wasm_func_get_param_types(fn,vm,&param);
    wasm_func_get_result_types(fn,vm,&result);
    if (param!=WASM_I32 || result!=WASM_I64) fail("Invalid buzz_run signature");
    auto destroy=wasm_runtime_destroy_exec_env;
    std::unique_ptr<std::remove_pointer_t<wasm_exec_env_t>,decltype(destroy)> env(
        wasm_runtime_create_exec_env(vm,256*1024),destroy);
    if (!env) fail("Cannot allocate WASM stack");
    constexpr unsigned base=1024*1024;
    if (input.size()>24*1024*1024 || !wasm_runtime_validate_app_addr(vm,base,input.size()))
        fail("WASM input exceeds memory");
    if (!input.isEmpty()) memcpy(wasm_runtime_addr_app_to_native(vm,base),input.constData(),input.size());
    wasm_val_t arg{},out{};
    arg.kind=WASM_I32;
    arg.of.i32=int(input.size());
    wasm_runtime_set_instruction_count_limit(env.get(),200000000);
    if (!wasm_runtime_call_wasm_a(env.get(),fn,1,&out,1,&arg)) {
        auto reason=wasm_runtime_get_exception(vm);
        fail(reason ? QString::fromUtf8(reason) : QStringLiteral("WASM trap"));
    }
    quint64 value=quint64(out.of.i64);
    unsigned offset=unsigned(value>>32), length=unsigned(value);
    if (!offset || length>32*1024*1024 || !wasm_runtime_validate_app_addr(vm,offset,length))
        fail("Invalid WASM result");
    return QByteArray(static_cast<const char*>(wasm_runtime_addr_app_to_native(vm,offset)),length);
}
}

// Android split build: the APK shell carries the runtime and UI; the lifted
// game is a separate libbuzzgame.so built on the device from the user's own
// copy (BuzzPrepare). The runtime needs only a handful of game symbols; they
// are reached through this bridge, which the shell exports so the module's own
// references (address comparisons, trampolines) see the same addresses.
//
// The module links against libmain.so. libmain is linked with -z global so it
// sits in the global lookup group: weak globals defined in shared headers
// (SPU probes, ps3_vm_watch_hook, ...) then resolve to one shell copy.
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <SDL.h>
#include <android/log.h>

namespace {

void* g_module = nullptr;

struct Forward { const char* name; void* fn; };

// Keep in step with the shell stubs below.
Forward g_forwards[] = {
    {"buzz_register_overrides", nullptr},
    {"ps3_load_prx_modules", nullptr},
    {"buzz_edge_stats", nullptr},
    {"buzz_image7_8638_native", nullptr},
    {"buzz_job_6eba_spu_func_00000BF8", nullptr},
    {"buzz_job_6eba_spu_func_00000D04", nullptr},
    {"buzz_job_6eba_spu_func_00002780", nullptr},
    {"buzz_job_6eba_spu_func_00002C00", nullptr},
    {"buzz_job_6eba_spu_func_00007118", nullptr},
    {"buzz_job_6eba_spu_func_00007DF8", nullptr},
};
enum { kRegisterOverrides, kLoadPrx, kEdgeStats, kImage7, kJobBF8, kJobD04,
       kJob2780, kJob2C00, kJob7118, kJob7DF8 };

[[noreturn]] void missing(const char* name)
{
    __android_log_print(ANDROID_LOG_FATAL, "BuzzGame", "game module lacks %s", name);
    fprintf(stderr, "[game-module] game module lacks %s\n", name);
    abort();
}

template <typename F>
F target(int index)
{
    void* fn = g_forwards[index].fn;
    if (!fn) missing(g_forwards[index].name);
    return reinterpret_cast<F>(fn);
}

struct FuncEntry { uint64_t addr; void (*func)(void*); const char* name; };

} // namespace

// The shell's function_table users are compiled with function_table renamed
// to these (see BuzzAndroidGameModule.cmake). The module's table is copied
// once at load; it is read-only afterwards.
enum : uint64_t { kFunctionTableCapacity = 65536 };
extern "C" {
FuncEntry buzz_shell_function_table[kFunctionTableCapacity + 1];
uint64_t buzz_shell_function_table_count;

void buzz_register_overrides(void) { target<void (*)(void)>(kRegisterOverrides)(); }
void ps3_load_prx_modules(void) { target<void (*)(void)>(kLoadPrx)(); }
void buzz_edge_stats(unsigned* jobs, unsigned long long* bytes)
{
    target<void (*)(unsigned*, unsigned long long*)>(kEdgeStats)(jobs, bytes);
}
void buzz_image7_8638_native(void* ctx) { target<void (*)(void*)>(kImage7)(ctx); }
void buzz_job_6eba_spu_func_00000BF8(void* ctx) { target<void (*)(void*)>(kJobBF8)(ctx); }
void buzz_job_6eba_spu_func_00000D04(void* ctx) { target<void (*)(void*)>(kJobD04)(ctx); }
void buzz_job_6eba_spu_func_00002780(void* ctx) { target<void (*)(void*)>(kJob2780)(ctx); }
void buzz_job_6eba_spu_func_00002C00(void* ctx) { target<void (*)(void*)>(kJob2C00)(ctx); }
void buzz_job_6eba_spu_func_00007118(void* ctx) { target<void (*)(void*)>(kJob7118)(ctx); }
void buzz_job_6eba_spu_func_00007DF8(void* ctx) { target<void (*)(void*)>(kJob7DF8)(ctx); }
}

// Returns an empty string on success, otherwise a message for the user.
std::string buzz_game_module_load()
{
    if (g_module) return {};
    std::string path;
    if (const char* env = getenv("BUZZ_GAME_MODULE"); env && *env) path = env;
    else {
        const char* files = SDL_AndroidGetInternalStoragePath();
        if (!files || !*files) return "Cannot locate the app files directory.";
        path = std::string(files) + "/game/libbuzzgame.so";
    }
    // Promote the shell into the global group even where -z global is not
    // honoured, before the module's relocations are processed.
    if (!dlopen("libmain.so", RTLD_NOW | RTLD_NOLOAD | RTLD_GLOBAL))
        fprintf(stderr, "[game-module] libmain.so promotion failed: %s\n", dlerror());
    g_module = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!g_module) return std::string("Cannot load the game module: ") + dlerror();

    const auto* table = static_cast<const FuncEntry*>(dlsym(g_module, "function_table"));
    const auto* count = static_cast<const uint64_t*>(dlsym(g_module, "function_table_count"));
    if (!table || !count) return "The game module has no function table.";
    if (*count > kFunctionTableCapacity) return "The game module's function table is too large.";
    memcpy(buzz_shell_function_table, table, (*count + 1) * sizeof(FuncEntry));
    buzz_shell_function_table_count = *count;

    Dl_info self{};
    dladdr(reinterpret_cast<void*>(&missing), &self);
    unsigned resolved = 0;
    for (auto& f : g_forwards) {
        f.fn = dlsym(g_module, f.name);
        // dlsym on the module handle starts at the module itself; never the stub.
        if (f.fn) {
            Dl_info info{};
            if (dladdr(f.fn, &info) && info.dli_fbase == self.dli_fbase) f.fn = nullptr;
            else ++resolved;
        }
    }
    fprintf(stderr, "[game-module] loaded %s: %llu functions, %u/%zu bridge symbols\n",
            path.c_str(), (unsigned long long)*count, resolved,
            sizeof(g_forwards) / sizeof(g_forwards[0]));
    if (!g_forwards[kRegisterOverrides].fn || !g_forwards[kLoadPrx].fn)
        return "The game module is incomplete.";
    return {};
}

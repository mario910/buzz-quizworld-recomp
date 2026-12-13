// Android split build: the APK shell carries the runtime and UI; the game is
// a separate libbuzzgame.so built on the device from the user's own copy
// (BuzzPrepare). The shell reaches the module through:
//   - generated trampolines (cmake/BuzzAndroidGameModule.symbols): exported
//     functions that jump through buzz_game_bridge_slots, filled here. The
//     module is linked with -Bsymbolic-non-weak-functions, so its own calls (including
//     those from its constructors, which run inside dlopen before the slots
//     are filled) bind directly to its definitions. A shell comparison against
//     a module function address uses buzz_game_module_symbol;
//   - a copy of the lifted function table for the runtime's readers.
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

extern "C" {
extern void* buzz_game_bridge_slots[];
extern const unsigned buzz_game_bridge_count;
extern const char* const buzz_game_bridge_names[];
}

namespace {

void* g_module = nullptr;

struct FuncEntry { uint64_t addr; void (*func)(void*); const char* name; };

} // namespace

// A trampoline whose function the module does not define lands here with its
// slot index in x17 (the trampolines set it; x16/x17 are free at calls).
extern "C" [[noreturn]] void buzz_game_bridge_missing_index(unsigned index)
{
    const char* name = index < buzz_game_bridge_count ? buzz_game_bridge_names[index] : "?";
    __android_log_print(ANDROID_LOG_FATAL, "BuzzGame", "game module lacks %s", name);
    fprintf(stderr, "[game-module] game module lacks %s\n", name);
    abort();
}

extern "C" __attribute__((naked)) void buzz_game_bridge_missing()
{
    __asm__ volatile("mov w0, w17\n"
                     "b buzz_game_bridge_missing_index\n");
}

// The shell's function_table users are compiled with function_table renamed
// to these (see BuzzAndroidGameModule.cmake). The module's table is copied
// once at load; it is read-only afterwards.
enum : uint64_t { kFunctionTableCapacity = 65536 };
extern "C" {
FuncEntry buzz_shell_function_table[kFunctionTableCapacity + 1];
uint64_t buzz_shell_function_table_count;
}

// The module's own definition of a symbol (after a successful load).
extern "C" void* buzz_game_module_symbol(const char* name)
{
    return g_module ? dlsym(g_module, name) : nullptr;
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

    // runtime_defaults chose its version-specific defaults from
    // BUZZ_GAME_FAMILY before any constructor ran; it must name this module.
    const char* built = static_cast<const char*>(dlsym(g_module, "buzz_game_family"));
    const char* started = getenv("BUZZ_GAME_FAMILY");
    if (!built) return "The game module carries no game version tag.";
    if (!started || strcmp(built, started) != 0)
        return std::string("The game module was built for ") + built + " but the app started as " +
               (started ? started : "(no version)") + ".";

    const auto* table = static_cast<const FuncEntry*>(dlsym(g_module, "function_table"));
    const auto* count = static_cast<const uint64_t*>(dlsym(g_module, "function_table_count"));
    if (!table || !count) return "The game module has no function table.";
    if (*count > kFunctionTableCapacity) return "The game module's function table is too large.";
    memcpy(buzz_shell_function_table, table, (*count + 1) * sizeof(FuncEntry));
    buzz_shell_function_table_count = *count;

    // dlsym on the module handle searches the module first, then its
    // dependencies -- the shell itself, whose trampoline must never fill its
    // own slot.
    Dl_info self{};
    dladdr(reinterpret_cast<void*>(&buzz_game_bridge_missing_index), &self);
    unsigned resolved = 0;
    std::string missing;
    for (unsigned i = 0; i < buzz_game_bridge_count; ++i) {
        void* fn = dlsym(g_module, buzz_game_bridge_names[i]);
        Dl_info info{};
        if (fn && dladdr(fn, &info) && info.dli_fbase == self.dli_fbase) fn = nullptr;
        if (fn) ++resolved;
        else missing += std::string(missing.empty() ? "" : ", ") + buzz_game_bridge_names[i];
        buzz_game_bridge_slots[i] = fn ? fn : reinterpret_cast<void*>(&buzz_game_bridge_missing);
    }
    fprintf(stderr, "[game-module] loaded %s (%s): %llu functions, %u/%u bridge symbols%s%s\n",
            path.c_str(), built, (unsigned long long)*count, resolved, buzz_game_bridge_count,
            missing.empty() ? "" : "; absent: ", missing.c_str());
    if (!dlsym(g_module, "buzz_register_overrides") || !dlsym(g_module, "ps3_load_prx_modules"))
        return "The game module is incomplete.";
    return {};
}

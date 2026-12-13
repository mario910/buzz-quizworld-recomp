#include "ppu_context.h"
#include "cellSaveData.h"
#include "sceNpTrophy.h"
#include "trophy_progress.h"

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <map>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

extern "C" void buzz_register_trophy_bridge();

namespace {
uint8_t guest_memory[128]{};
std::map<uint32_t, void (*)(ppu_context*)> handlers;
s32 trophy_result = CELL_OK;
s32 save_result = CELL_OK;
unsigned original_calls = 0;

void check(bool value, const char* message)
{
    if (!value) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}
}

extern "C" {
uint8_t* vm_base = guest_memory;
}

extern "C" void ps3_hle_register_ctx(uint32_t nid, const char*, void (*handler)(ppu_context*))
{
    handlers.emplace(nid, handler);
}

extern "C" s32 sceNpTrophyUnlockTrophy(SceNpTrophyContext context, SceNpTrophyHandle handle,
                                      SceNpTrophyId, SceNpTrophyId* platinum)
{
    check(context == 2 && handle == 3 && reinterpret_cast<uintptr_t>(platinum) == 0x9000,
          "Guest trophy arguments changed");
    ++original_calls;
    return trophy_result;
}

extern "C" s32 cellSaveDataAutoLoad2(u32 version, const char*, u32, CellSaveDataSetBuf*,
                                    CellSaveDataStatCallback, CellSaveDataFileCallback,
                                    u32, void* userdata)
{
    check(version == 2 && reinterpret_cast<uintptr_t>(userdata) == 0xa000,
          "Guest save arguments changed");
    ++original_calls;
    return save_result;
}

extern "C" s32 sceNpTrophyGetTrophyUnlockState(SceNpTrophyContext context, SceNpTrophyHandle handle,
                                                SceNpTrophyFlagArray* flags, u32* count)
{
    const auto flag_address = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(flags));
    const auto count_address = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(count));
    check(context == 2 && handle == 3 && flag_address == 16 && count_address == 48,
          "Guest trophy state arguments changed");
    guest_memory[flag_address + 3] = 1u << 2;  // An unlisted trophy.
    guest_memory[flag_address + 7] = 1u << 5;  // Trophy 37, already earned.
    guest_memory[count_address + 3] = 44;
    ++original_calls;
    return CELL_OK;
}

int main(int argc, char**)
{
    const bool standalone = argc > 1;
#ifdef _WIN32
    HANDLE server = INVALID_HANDLE_VALUE;
    if (standalone) {
        SetEnvironmentVariableW(L"RL_SESSION", nullptr);
    } else {
        wchar_t path[96];
        std::swprintf(path, sizeof(path) / sizeof(*path),
                      LR"(\\.\pipe\RecompLauncher-BuzzTest-%lu)", GetCurrentProcessId());
        server = CreateNamedPipeW(path, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE,
                                  1, 4096, 4096, 0, nullptr);
        check(server != INVALID_HANDLE_VALUE, "Could not create the test pipe");
        check(SetEnvironmentVariableW(L"RL_SESSION", path), "Could not set RL_SESSION");
    }
#else
    int server = -1;
    char directory[] = "/tmp/buzz-trophy-test-XXXXXX";
    sockaddr_un address{};
    if (standalone) {
        unsetenv("RL_SESSION");
    } else {
        check(mkdtemp(directory) != nullptr, "Could not create a temporary socket directory");
        address.sun_family = AF_UNIX;
        std::snprintf(address.sun_path, sizeof(address.sun_path), "%s/session.sock", directory);
        server = socket(AF_UNIX, SOCK_STREAM, 0);
        check(server >= 0 && bind(server, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 &&
                  listen(server, 1) == 0, "Could not listen at the test socket");
        check(setenv("RL_SESSION", address.sun_path, 1) == 0, "Could not set RL_SESSION");
    }
#endif

    buzz_register_trophy_bridge();
    // Import NIDs from the BCES00647 retail executable.
    const auto unlock = handlers.at(0x8CEEDD21u); // sceNpTrophyUnlockTrophy
    const auto load = handlers.at(0xFBD5C856u);   // cellSaveDataAutoLoad2
    const auto read = handlers.at(0xB3AC3478u);   // sceNpTrophyGetTrophyUnlockState
    ppu_context ctx{};
    ctx.gpr[3] = 2;
    ctx.gpr[4] = 3;
    ctx.gpr[5] = 16;
    ctx.gpr[6] = 48;
    read(&ctx);
    buzz_trophies::Toast toast;
    check(ctx.gpr[3] == CELL_OK && buzz_trophies::progress.earned() == (uint64_t{1} << 37) &&
          !toast.update(buzz_trophies::progress, 100), "Saved trophies should be restored silently");
    const auto unlock_id = [&](int id) {
        ctx.gpr[3] = 2;
        ctx.gpr[4] = 3;
        ctx.gpr[5] = id;
        ctx.gpr[6] = 0xfeed000000009000ull;
        unlock(&ctx);
        check(ctx.gpr[3] == static_cast<uint64_t>(static_cast<int64_t>(trophy_result)),
              "Guest trophy status changed");
    };
    const auto load_save = [&](s32 result) {
        save_result = result;
        ctx.gpr[3] = 2;
        ctx.gpr[10] = 0xfeed00000000a000ull;
        load(&ctx);
        check(ctx.gpr[3] == static_cast<uint64_t>(static_cast<int64_t>(result)),
              "Guest save status changed");
    };
    load_save(-1);
    load_save(CELL_OK);
    unlock_id(8);
    trophy_result = static_cast<s32>(SCE_NP_TROPHY_ERROR_ALREADY_UNLOCKED);
    unlock_id(8);
    trophy_result = static_cast<s32>(SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT);
    unlock_id(9);
    trophy_result = CELL_OK;
    unlock_id(0);
    unlock_id(2);
    check(original_calls == 8, "The original PS3 handlers did not receive every call");
    check(buzz_trophies::progress.earned() == ((uint64_t{1} << 37) | (uint64_t{1} << 8)),
          "The browser should show only listed trophies the player earned");
    const auto* first = toast.update(buzz_trophies::progress, 101);
    check(first && first->id == 8, "A new trophy should appear in the popup");
    check(toast.update(buzz_trophies::progress, 101 + buzz_trophies::Toast::duration_ms - 1) == first &&
          !toast.update(buzz_trophies::progress, 101 + buzz_trophies::Toast::duration_ms),
          "The popup should time out without repeating");

    buzz_trophies::Progress burst;
    buzz_trophies::Toast queued;
    burst.unlock(8);
    const auto* shown = queued.update(burst, 0);
    check(shown && shown->id == 8, "The first trophy should appear immediately");
    burst.unlock(9);
    check(queued.update(burst, 500) == shown, "A new popup must wait for the current one");
    const auto* next = queued.update(burst, buzz_trophies::Toast::duration_ms);
    check(next && next->id == 9, "A second trophy should get its own popup");
    if (standalone)
        return 0;

    const std::string expected = "{\"t\":\"hello\",\"sdk\":1,\"console\":\"ps3\",\"memory\":false}\n"
                                 "{\"t\":\"save_loaded\",\"frame\":0}\n"
                                 "{\"t\":\"native\",\"id\":8}\n";
    char buffer[512];
    std::string actual;
#ifdef _WIN32
    check(ConnectNamedPipe(server, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED,
          "The test pipe did not connect");
    DWORD available = 0;
    DWORD bytes = 0;
    check(PeekNamedPipe(server, nullptr, 0, nullptr, &available, nullptr) &&
          available > 0 && available <= sizeof(buffer) &&
          ReadFile(server, buffer, available, &bytes, nullptr), "Could not read trophy messages");
    actual.assign(buffer, bytes);
    CloseHandle(server);
#else
    const auto client = accept(server, nullptr, nullptr);
    check(client >= 0, "The test socket did not connect");
    for (ssize_t bytes; (bytes = recv(client, buffer, sizeof(buffer), MSG_DONTWAIT)) > 0;)
        actual.append(buffer, static_cast<size_t>(bytes));
    close(client);
    close(server);
    unlink(address.sun_path);
    rmdir(directory);
#endif
    check(actual == expected, "The trophy messages did not match the launcher protocol");
    unlock_id(9); // A disconnected launcher must never interfere with the game.
}

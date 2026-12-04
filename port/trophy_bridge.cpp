#include "ppu_context.h"
#include "ps3emu/endian.h"
#include "ps3emu/nid.h"
#include "cellSaveData.h"
#include "sceNpTrophy.h"
#include "trophy_progress.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

extern "C" void ps3_hle_register_ctx(uint32_t, const char*, void (*)(ppu_context*));
extern "C" uint8_t* vm_base;

namespace {
// RecompAchievements v1, native events only. Standalone play has no RL_SESSION.
class TrophyChannel {
public:
    TrophyChannel()
    {
#ifdef _WIN32
        wchar_t path[256];
        const auto size = GetEnvironmentVariableW(L"RL_SESSION", path,
                                                   static_cast<DWORD>(std::size(path)));
        constexpr std::wstring_view prefix = LR"(\\.\pipe\RecompLauncher-)";
        if (size <= prefix.size() || size >= std::size(path) ||
            std::wstring_view(path, size).substr(0, prefix.size()) != prefix)
            return;
        pipe = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, 0, nullptr);
        DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
        if (pipe != INVALID_HANDLE_VALUE && !SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr))
            close();
#else
        const char* path = std::getenv("RL_SESSION");
        sockaddr_un address{};
        if (!path || path[0] != '/' || std::strlen(path) >= sizeof(address.sun_path))
            return;
        address.sun_family = AF_UNIX;
        std::strcpy(address.sun_path, path);
        fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd >= 0 && (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
                        fcntl(fd, F_SETFL, O_NONBLOCK) < 0 ||
                        connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) < 0))
            close();
#endif
        send_line("{\"t\":\"hello\",\"sdk\":1,\"console\":\"ps3\",\"memory\":false}\n");
    }

    ~TrophyChannel() { close(); }

    void send_line(std::string_view line)
    {
        std::lock_guard lock(mutex);
#ifdef _WIN32
        DWORD bytes = 0;
        if (pipe != INVALID_HANDLE_VALUE &&
            (!WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &bytes, nullptr) ||
             bytes != line.size()))
            close();
#else
        if (fd >= 0 && send(fd, line.data(), line.size(), MSG_NOSIGNAL) !=
                           static_cast<ssize_t>(line.size()))
            close();
#endif
    }

private:
    void close()
    {
#ifdef _WIN32
        if (pipe != INVALID_HANDLE_VALUE)
            CloseHandle(pipe);
        pipe = INVALID_HANDLE_VALUE;
#else
        if (fd >= 0)
            ::close(fd);
        fd = -1;
#endif
    }

    std::mutex mutex;
#ifdef _WIN32
    HANDLE pipe = INVALID_HANDLE_VALUE;
#else
    int fd = -1;
#endif
};

TrophyChannel& channel()
{
    static TrophyChannel instance;
    return instance;
}

void unlock_trophy(ppu_context* ctx)
{
    const auto id = static_cast<SceNpTrophyId>(ctx->gpr[5]);
    const auto platinum = static_cast<uintptr_t>(static_cast<uint32_t>(ctx->gpr[6]));
    const auto result = sceNpTrophyUnlockTrophy(static_cast<SceNpTrophyContext>(ctx->gpr[3]),
        static_cast<SceNpTrophyHandle>(ctx->gpr[4]), id, reinterpret_cast<SceNpTrophyId*>(platinum));
    ctx->gpr[3] = static_cast<uint64_t>(static_cast<int64_t>(result));
    if (result != CELL_OK || !buzz_trophies::progress.unlock(id))
        return;
    char message[48];
    std::snprintf(message, sizeof(message), "{\"t\":\"native\",\"id\":%d}\n", id);
    channel().send_line(message);
}

void read_unlock_state(ppu_context* ctx)
{
    const auto flags = static_cast<uint32_t>(ctx->gpr[5]);
    const auto count = static_cast<uint32_t>(ctx->gpr[6]);
    const auto result = sceNpTrophyGetTrophyUnlockState(static_cast<SceNpTrophyContext>(ctx->gpr[3]),
        static_cast<SceNpTrophyHandle>(ctx->gpr[4]),
        reinterpret_cast<SceNpTrophyFlagArray*>(static_cast<uintptr_t>(flags)),
        reinterpret_cast<u32*>(static_cast<uintptr_t>(count)));
    ctx->gpr[3] = static_cast<uint64_t>(static_cast<int64_t>(result));
    if (result == CELL_OK) {
        // The catalog uses the first two big-endian flag words.
        uint32_t guest_words[2];
        std::memcpy(guest_words, vm_base + flags, sizeof(guest_words));
        const auto bits = uint64_t{ps3_bswap32(guest_words[0])} |
                          (uint64_t{ps3_bswap32(guest_words[1])} << 32);
        buzz_trophies::progress.restore(bits);
    }
}

void load_save(ppu_context* ctx)
{
    const auto guest = [ctx](unsigned reg) {
        return static_cast<uintptr_t>(static_cast<uint32_t>(ctx->gpr[reg]));
    };
    const auto result = cellSaveDataAutoLoad2(static_cast<u32>(ctx->gpr[3]),
        reinterpret_cast<const char*>(guest(4)), static_cast<u32>(ctx->gpr[5]),
        reinterpret_cast<CellSaveDataSetBuf*>(guest(6)),
        reinterpret_cast<CellSaveDataStatCallback>(guest(7)),
        reinterpret_cast<CellSaveDataFileCallback>(guest(8)),
        static_cast<u32>(ctx->gpr[9]), reinterpret_cast<void*>(guest(10)));
    ctx->gpr[3] = static_cast<uint64_t>(static_cast<int64_t>(result));
    if (result == CELL_OK)
        channel().send_line("{\"t\":\"save_loaded\",\"frame\":0}\n");
}
}

extern "C" void buzz_register_trophy_bridge()
{
    channel();
    ps3_hle_register_ctx(ps3_compute_nid("sceNpTrophyUnlockTrophy"),
                         "sceNpTrophyUnlockTrophy", unlock_trophy);
    ps3_hle_register_ctx(ps3_compute_nid("sceNpTrophyGetTrophyUnlockState"),
                         "sceNpTrophyGetTrophyUnlockState", read_unlock_state);
    ps3_hle_register_ctx(ps3_compute_nid("cellSaveDataAutoLoad2"),
                         "cellSaveDataAutoLoad2", load_save);
}

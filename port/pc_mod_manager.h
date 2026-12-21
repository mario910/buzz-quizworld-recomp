#pragma once
#include <filesystem>
#include <string>
#include <vector>
#include <cstdlib>
#include <cerrno>
#if !defined(_WIN32) && !defined(__ANDROID__)
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
extern char **environ;
#endif

namespace buzz_pc {
inline bool polishMods() {
    const char* code = std::getenv("BUZZ_MOD_LANGUAGE");
    if (code && *code) return std::string(code).compare(0, 2, "pl") == 0;
#ifdef _WIN32
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_POLISH;
#else
    code = std::getenv("LANG");
    return code && std::string(code).compare(0, 2, "pl") == 0;
#endif
}

// Use the launcher-provided program or the Studio in the desktop package.
// Never search PATH, the game data directory or a mod for an executable.
inline bool openModManager(const char* view) {
    namespace fs = std::filesystem;
    std::error_code ec;
    auto runtime = fs::current_path(ec);
    if (ec) return false;
    const auto language = polishMods() ? "pl" : "en";
#ifdef _WIN32
    wchar_t buffer[32768];
    const auto size = GetEnvironmentVariableW(L"BUZZ_MOD_STUDIO",buffer,32768);
    if (size >= 32768) return false;
    fs::path program;
    if (size) program = buffer;
    else {
        const auto n = GetModuleFileNameW(nullptr,buffer,32768);
        if (!n || n >= 32768) return false;
        auto dir = fs::path(buffer).parent_path();
        program = dir / L"BuzzQuestionStudio.exe";
        if (!fs::is_regular_file(program,ec) && dir.filename()==L"game" &&
            dir.parent_path().filename()==L"recompdata")
            program = dir.parent_path().parent_path() / L"BuzzQuestionStudio.exe";
    }
    if (!program.is_absolute() || !fs::is_regular_file(program,ec)) return false;
    auto cmd = L"\"" + program.wstring() + L"\" --show-mods --mod-runtime \"" + runtime.wstring() +
               L"\" --mod-view " + fs::path(view).wstring() + L" --ui-language " + fs::path(language).wstring();
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,
                        program.parent_path().c_str(),&startup,&process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
#elif !defined(__ANDROID__)
    const char* path = std::getenv("BUZZ_MOD_STUDIO");
    if (!path || !fs::path(path).is_absolute()) return false;
    std::vector<std::string> args{path};
    if (std::getenv("BUZZ_MOD_APPIMAGE")) args.emplace_back("--studio");
    args.insert(args.end(),{"--show-mods","--mod-runtime",runtime.string(),"--mod-view",view,"--ui-language",language});
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    pid_t pid;
    if (posix_spawn(&pid,path,nullptr,nullptr,argv.data(),environ)) return false;
    std::thread([pid]{while(waitpid(pid,nullptr,0)<0 && errno==EINTR) {}}).detach();
    return true;
#else
    return false;
#endif
}
}

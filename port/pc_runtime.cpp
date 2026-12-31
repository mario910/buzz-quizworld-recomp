#include "pc_runtime.h"
#include "framework/desktop_profile.h"
#ifdef BUZZ_REVIVAL
#include "online_config.h"
#endif
#include "studio_graphics.h"
#include "pc_settings_file.h"
#include "pc_texture_upscaler.h"
#include "ps3emu/host_controls.h"
#include <chrono>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <stdexcept>
#include <algorithm>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif !defined(__ANDROID__)
#include <signal.h>
#include <spawn.h>
#include <unistd.h>
extern char** environ;
#endif

namespace {
namespace fs=std::filesystem;
std::unique_ptr<buzz_pc::State> state;
std::mutex apply_mutex;
std::atomic<bool> performance_overlay{false};
std::atomic<bool> button_hints{true};
fs::path preferences_file;
buzz_pc::Preferences started_with; // settings this run started with (file or defaults)
unsigned phone_players=8;
buzz_phone::Server::Input phone_input;
bool configure_phone(const buzz_pc::Preferences& p,std::string& error) {
    if(!phone_input)return true;
    if(!p.phone_buzzers){buzz_phone::host().stop();return true;}
    return buzz_phone::host().start(p.phone_port,phone_players,phone_input,error);
}
bool renderer_available(buzz_pc::Renderer r) {
    if(r==buzz_pc::Renderer::automatic)return true;
#if defined(BUZZ_EXPERIMENTAL_VULKAN)
    return r==buzz_pc::Renderer::vulkan;
#elif defined(_WIN32)
    return r==buzz_pc::Renderer::d3d12;
#elif defined(PS3RECOMP_RSX_VULKAN)
    return r==buzz_pc::Renderer::vulkan;
#else
    return false;
#endif
}
void atomic_save(const buzz_pc::Preferences& p) {
    buzz_pc_write_file_atomic(preferences_file,buzz_pc::serialize(p));
}
// Phone hosting is remembered as soon as it is switched, without also saving
// other live changes the player has not chosen to save. Base: the saved file,
// or (none yet) the settings this run started with.
void save_phone_hosting(const buzz_pc::Preferences& p,const buzz_pc::Preferences& fallback) {
    buzz_pc::Preferences saved=fallback;
    std::error_code ec;
    if(fs::is_regular_file(preferences_file,ec)&&fs::file_size(preferences_file,ec)<=4096) {
        std::ifstream in(preferences_file,std::ios::binary);
        std::string text{std::istreambuf_iterator<char>(in),{}},error;bool display_reset=false;
        buzz_pc::Preferences parsed=fallback;
        if(in.is_open()&&buzz_pc::parse_with_display_fallback(text,parsed,error,display_reset))saved=parsed;
    }
    if(saved.phone_buzzers==p.phone_buzzers&&saved.phone_startup_qr==p.phone_startup_qr&&saved.phone_port==p.phone_port)return;
    saved.phone_startup_qr=p.phone_startup_qr;saved.phone_buzzers=p.phone_buzzers;saved.phone_port=p.phone_port;
    atomic_save(saved);
    fprintf(stderr,"[phone] hosting %s is remembered for the next start\n",p.phone_buzzers?"on":"off");
}
void apply_live(const buzz_pc::Preferences& p) {
    buzz::active_studio_effects().store(p.studio_effects.value_or(buzz::selected_effects(p.studio_profile)),std::memory_order_relaxed);
    performance_overlay.store(p.performance_overlay,std::memory_order_relaxed);
    button_hints.store(p.button_hints,std::memory_order_relaxed);
    ps3_host_set_volume(p.volume_percent);
    ps3_host_set_frame_limit(p.fps_limit);
    ps3_host_set_fullscreen(p.fullscreen);
    ps3_host_set_window_size(p.window_width,p.window_height);
    ps3_host_set_upscaler(p.upscaler==buzz_pc::Upscaler::fsr1?PS3_HOST_UPSCALE_FSR1:PS3_HOST_UPSCALE_BILINEAR,p.fsr_sharpness);
}
}
bool buzz_pc_runtime_init() {
    try {
        std::lock_guard lock(apply_mutex);
#if defined(__ANDROID__) || defined(__linux__) || (defined(_WIN32) && defined(BUZZ_EXPERIMENTAL_VULKAN))
        // The SDK's Vulkan translator has a versioned disk cache, separate
        // from RSX_SHADER_CACHE_DIR (the D3D shader cache). Without this setup
        // Android repeated glslang/legalization work on every cold process.
        // An explicit override, including an empty string to disable, wins.
        // Linux/Steam Deck (2026-11-14): the same work ran on the RSX thread
        // whenever a shader first appeared; warm cache, menu 60-120 s: frames
        // over 50 ms 12-13 -> 1-2, worst 100 -> 55 ms, boot stall 1.7 -> 0.35 s.
        if (!std::getenv("PS3RECOMP_SPIRV_CACHE")) {
            // The translator uses narrow fopen. Keep the path relative so
            // a non-ASCII Windows installation path need not be transcoded.
            constexpr auto directory = "spirv-cache";
            std::error_code error;
            fs::create_directories(directory, error);
            if (!error && fs::is_directory(directory, error)) {
#ifdef _WIN32
                if (_putenv_s("PS3RECOMP_SPIRV_CACHE", directory) == 0)
#else
                if (setenv("PS3RECOMP_SPIRV_CACHE", directory, 0) == 0)
#endif
                    std::fprintf(stderr,"[spirv-cache] disk cache: %s\n",directory);
            } else {
                std::fprintf(stderr,"[spirv-cache] Cannot create cache directory; using the memory cache\n");
            }
        }
#endif
        buzz_pc::Preferences p;
        if constexpr (!buzz_pc::world_features) {
            p.fullscreen=false;
            p.fps_limit=0;
        }
        // Quiz World starts at the game's 30 FPS
        // target (Preferences' default); an explicit file still wins, even 0.
        const char* offline=getenv("BUZZ_OFFLINE");p.offline=!offline||std::string(offline)!="0";
        preferences_file=buzz_pc::profile_directory()/"pc-settings.ini";
#ifdef _WIN32
        if(const wchar_t* custom=_wgetenv(L"BUZZ_PC_SETTINGS"))preferences_file=fs::absolute(fs::path(custom));
#else
        if(const char* custom=getenv("BUZZ_PC_SETTINGS"))preferences_file=fs::absolute(fs::u8path(custom));
#endif
        const bool configured=fs::exists(preferences_file);
        if(configured) {
            if(!fs::is_regular_file(preferences_file)||fs::file_size(preferences_file)>4096)throw std::runtime_error("Invalid/oversized pc-settings.ini");
            std::ifstream in(preferences_file,std::ios::binary);if(!in)throw std::runtime_error("Cannot read pc-settings.ini");
            std::string text{std::istreambuf_iterator<char>(in),{}},error;
            bool display_reset=false;
            if(!buzz_pc::parse_with_display_fallback(text,p,error,display_reset))throw std::runtime_error(error);
            if(display_reset)fprintf(stderr,"[pc-settings] %s; using the default display and texture pack settings\n",error.c_str());
            if constexpr (!buzz_pc::world_features) {
                p.aspect_ratio=buzz_pc::AspectRatio::wide16x9;
                p.offline=true;
            }
            bool offlineForSession = p.offline;
#ifdef BUZZ_REVIVAL
            if (buzz_revival::attached()) offlineForSession = false;
#endif
            if(!renderer_available(p.renderer))throw std::runtime_error("Requested renderer is not available in this build");
#ifdef _WIN32
            if(_putenv_s("BUZZ_OFFLINE",offlineForSession?"1":"0"))throw std::runtime_error("Cannot select offline policy");
#else
            if(setenv("BUZZ_OFFLINE",offlineForSession?"1":"0",1))throw std::runtime_error("Cannot select offline policy");
#endif
            apply_live(p);
            // Read once by the renderer when it creates its targets.
            ps3_host_set_render_scale(p.render_scale);
        }
        else {
#if defined(__ANDROID__) || defined(__APPLE__)
            apply_live(p);
#else
            buzz::active_studio_effects().store(buzz::selected_effects(p.studio_profile),std::memory_order_relaxed);
            ps3_host_set_frame_limit(p.fps_limit);
            ps3_host_set_fullscreen(p.fullscreen);
#endif
        }
        // Read once by the renderer's first texture upload. Defaults apply
        // without a settings file too: an empty or missing folder costs nothing.
        {
            // Automatic upscaling feeds on the dump and loads through replace/.
            const bool upscale=p.texture_auto_upscale&&buzz_pc::start_texture_upscaler(buzz_pc::profile_directory()/"textures");
            const unsigned flags=(p.texture_replace||upscale?PS3_HOST_TEXPACK_REPLACE:0u)|(p.texture_dump||upscale?PS3_HOST_TEXPACK_DUMP:0u);
            const auto dir=(buzz_pc::profile_directory()/"textures").u8string();
            if(!ps3_host_set_texture_pack(reinterpret_cast<const char*>(dir.c_str()),flags))
                fprintf(stderr,"[pc-settings] texture pack folder path is too long; texture packs disabled\n");
        }
        state=std::make_unique<buzz_pc::State>(p);started_with=p;
        performance_overlay.store(p.performance_overlay,std::memory_order_relaxed);
        button_hints.store(p.button_hints,std::memory_order_relaxed);
        fprintf(stderr,"[pc-settings] configured=%d volume=%u%% cap=%u fullscreen=%d offline=%d window=%ux%u render_scale=%u%% texture_replace=%d texture_dump=%d texture_auto_upscale=%d\n",configured,p.volume_percent,p.fps_limit,p.fullscreen,p.offline,p.window_width,p.window_height,p.render_scale,p.texture_replace,p.texture_dump,p.texture_auto_upscale);
        return true;
    }catch(const std::exception& e){fprintf(stderr,"[pc-settings] %s\n",e.what());return false;}
}
buzz_pc::Preferences buzz_pc_requested_preferences() {
    std::lock_guard lock(apply_mutex);
    return state?state->requested():buzz_pc::Preferences{};
}
bool buzz_pc_button_hints_enabled() {
    return button_hints.load(std::memory_order_relaxed);
}
bool buzz_pc_performance_overlay_enabled() {
    return performance_overlay.load(std::memory_order_relaxed);
}
unsigned buzz_pc_active_render_scale() {
    std::lock_guard lock(apply_mutex);
    return state?state->active().render_scale:100;
}
buzz_pc::AspectRatio buzz_pc_active_aspect_ratio() {
    std::lock_guard lock(apply_mutex);
    return state?state->active().aspect_ratio:buzz_pc::AspectRatio::wide16x9;
}
void buzz_pc_phone_initialize(unsigned players,buzz_phone::Server::Input input) {
    std::lock_guard lock(apply_mutex);phone_players=players;phone_input=std::move(input);
    // Phones keep their QR code and player slots across restarts.
    buzz_phone::host().set_persistence(buzz_pc::profile_directory()/"phone-pairing.txt");
    std::string error;
    if(state&&!configure_phone(state->active(),error))fprintf(stderr,"[phone] %s\n",error.c_str());
}
buzz_pc::Change buzz_pc_apply_preferences(const buzz_pc::Preferences& p,bool persist) {
    std::lock_guard lock(apply_mutex);
    if(!state)return {false,0,0,"PC settings are not initialized"};
    std::string error;
    if(!buzz_pc::validate(p,error))return {false,0,0,error};
    if(!renderer_available(p.renderer))return {false,0,0,"Requested renderer is not available in this build"};
    const auto previous=state->active();
    try {
        if(!configure_phone(p,error)){
            std::string ignored;configure_phone(previous,ignored);
            return {false,0,0,error};
        }
        if(persist)atomic_save(p);
        else if(p.phone_buzzers!=previous.phone_buzzers||p.phone_startup_qr!=previous.phone_startup_qr||p.phone_port!=previous.phone_port) {
            try {save_phone_hosting(p,started_with);}
            catch(const std::exception& e){fprintf(stderr,"[phone] could not remember hosting: %s\n",e.what());}
        }
        auto result=state->apply(p);
        if(result.accepted)apply_live(state->active());
        return result;
    }catch(const std::exception& e){std::string ignored;configure_phone(previous,ignored);return {false,0,0,e.what()};}
}
bool buzz_pc_save_input_preferences(const buzz_input::Config& input,std::string& error) {
    std::string text;
    if(!buzz_input_format_config(input,text,error))return false;
    try {buzz_pc_write_file_atomic(buzz_pc::profile_directory()/"input-settings.ini",text);return true;}
    catch(const std::exception& e){error=e.what();return false;}
}

// Restart (desktop). The new copy gets BUZZ_RESTART_AFTER_PID and waits for
// this process to end first, so buzzers, the phone port and save data are
// free when it boots.
#if defined(_WIN32)
bool buzz_pc_spawn_restart() {
    std::wstring exe(32768,L'\0');
    const DWORD length=GetModuleFileNameW(nullptr,exe.data(),DWORD(exe.size()));
    if(!length||length>=exe.size())return false;
    exe.resize(length);
    std::wstring command=GetCommandLineW();
    // Pass on only the standard handles (log redirection), never sockets or
    // device handles this copy still holds.
    HANDLE handles[3];DWORD count=0;
    for(DWORD which:{STD_INPUT_HANDLE,STD_OUTPUT_HANDLE,STD_ERROR_HANDLE}) {
        HANDLE h=GetStdHandle(which);DWORD flags=0;
        if(!h||h==INVALID_HANDLE_VALUE||!GetHandleInformation(h,&flags))continue;
        if(std::find(handles,handles+count,h)!=handles+count)continue;
        if(SetHandleInformation(h,HANDLE_FLAG_INHERIT,HANDLE_FLAG_INHERIT))handles[count++]=h;
    }
    SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
    std::vector<char> storage(bytes);
    auto* attributes=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if(!InitializeProcThreadAttributeList(attributes,1,0,&bytes))return false;
    if(count&&!UpdateProcThreadAttribute(attributes,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,count*sizeof(HANDLE),nullptr,nullptr)) {
        DeleteProcThreadAttributeList(attributes);return false;
    }
    STARTUPINFOEXW info{};info.StartupInfo.cb=sizeof(info);info.lpAttributeList=attributes;
    if(count) {
        info.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        info.StartupInfo.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
        info.StartupInfo.hStdOutput=GetStdHandle(STD_OUTPUT_HANDLE);
        info.StartupInfo.hStdError=GetStdHandle(STD_ERROR_HANDLE);
    }
    SetEnvironmentVariableW(L"BUZZ_RESTART_AFTER_PID",std::to_wstring(GetCurrentProcessId()).c_str());
    PROCESS_INFORMATION process{};
    const BOOL started=CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,count?TRUE:FALSE,
                                      EXTENDED_STARTUPINFO_PRESENT|CREATE_UNICODE_ENVIRONMENT,nullptr,nullptr,&info.StartupInfo,&process);
    SetEnvironmentVariableW(L"BUZZ_RESTART_AFTER_PID",nullptr);
    DeleteProcThreadAttributeList(attributes);
    if(!started){std::fprintf(stderr,"[pc-menu] restart failed: CreateProcess error %lu\n",GetLastError());return false;}
    CloseHandle(process.hThread);CloseHandle(process.hProcess);
    return true;
}
void buzz_pc_wait_for_restart() {
    const wchar_t* text=_wgetenv(L"BUZZ_RESTART_AFTER_PID");
    if(!text)return;
    const DWORD pid=DWORD(wcstoul(text,nullptr,10));
    SetEnvironmentVariableW(L"BUZZ_RESTART_AFTER_PID",nullptr);
    if(HANDLE previous=OpenProcess(SYNCHRONIZE,FALSE,pid)) {
        std::fprintf(stderr,"[boot] restart: waiting for the previous game (PID %lu) to exit\n",pid);
        if(WaitForSingleObject(previous,30000)==WAIT_TIMEOUT)std::fprintf(stderr,"[boot] restart: still running after 30 s; starting anyway\n");
        CloseHandle(previous);
    }
}
#elif defined(__ANDROID__)
bool buzz_pc_spawn_restart() {return false;} // the activity restarts the process
void buzz_pc_wait_for_restart() {}
#else
bool buzz_pc_spawn_restart() {
    std::error_code error;
    const auto exe=fs::read_symlink("/proc/self/exe",error);
    if(error)return false;
    std::ifstream in("/proc/self/cmdline",std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in),{}};
    std::vector<std::string> args;
    for(size_t at=0;at<text.size();){const size_t end=text.find('\0',at);args.push_back(text.substr(at,end-at));if(end==std::string::npos)break;at=end+1;}
    if(args.empty())args.push_back(exe.string());
    std::vector<char*> argv;for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);
    setenv("BUZZ_RESTART_AFTER_PID",std::to_string(getpid()).c_str(),1);
    pid_t child=0;
    const int result=posix_spawn(&child,exe.c_str(),nullptr,nullptr,argv.data(),environ);
    unsetenv("BUZZ_RESTART_AFTER_PID");
    if(result){std::fprintf(stderr,"[pc-menu] restart failed: posix_spawn error %d\n",result);return false;}
    return true;
}
void buzz_pc_wait_for_restart() {
    const char* text=getenv("BUZZ_RESTART_AFTER_PID");
    if(!text)return;
    const pid_t pid=pid_t(strtol(text,nullptr,10));
    unsetenv("BUZZ_RESTART_AFTER_PID");
    // Inherited descriptors (sockets, devices) belong to the previous copy.
    for(int fd=3;fd<1024;++fd)close(fd);
    std::fprintf(stderr,"[boot] restart: waiting for the previous game (PID %d) to exit\n",int(pid));
    for(int i=0;i<300&&pid>0&&kill(pid,0)==0;++i)usleep(100000);
}
#endif

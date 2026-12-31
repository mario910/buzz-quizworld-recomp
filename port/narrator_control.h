#pragma once
#include "narrator.h"
#ifdef _WIN32
#include <windows.h>
#elif !defined(__ANDROID__)
#include <cerrno>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <crt_externs.h>
#else
extern char **environ;
#endif
#endif

namespace buzz_narrator {
// The overlay owns the process and status. Only active and volume cross over
// to the game and mixer threads. The launcher can supply a prestarted engine.
struct Control {
    enum Phase { off, checking, consent, loading, on, stopping, error };
    Phase phase=external()?on:off;
    std::string detail;
    Clock::time_point pollAt{};
#ifdef _WIN32
    HANDLE process=nullptr;
    ~Control(){ if(process) CloseHandle(process); }
#elif !defined(__ANDROID__)
    pid_t process=0;
#endif
    static bool available(){
#ifndef __ANDROID__
        return true;
#else
        return external();
#endif
    }
    void fail(const std::string& message){
        phase=error;
        detail=message;
        active.store(false);
    }
    bool signal(const char* name){
        if(std::ofstream(directory()/name).put('1'))return true;
        fail("session");
        return false;
    }
    void stop(){
        submit({});
        active.store(false);
        detail.clear();
        phase=off;
#ifndef __ANDROID__
        if(process && signal("stop"))phase=stopping;
#endif
    }
    void confirm(){
        if(phase==consent && signal("confirm")){phase=loading;detail="Downloading...";}
    }
    void start(){
        if(external()){active.store(true);phase=on;return;}
#ifndef __ANDROID__
        if(process)return;
        namespace fs=std::filesystem;
        try{
#ifdef _WIN32
            std::wstring name(32768,0);
            DWORD count=GetModuleFileNameW(nullptr,name.data(),DWORD(name.size()));
            if(!count || count>=name.size())return fail("engine");
            name.resize(count);
            fs::path game(name),base=game.parent_path();
#else
#ifdef __APPLE__
            uint32_t size=0;
            char unused=0;
            _NSGetExecutablePath(&unused,&size);
            std::vector<char> path(size);
            if(_NSGetExecutablePath(path.data(),&size))return fail("engine");
            auto game=fs::canonical(path.data());
            auto env=*_NSGetEnviron();
#else
            auto game=fs::canonical("/proc/self/exe");
            auto env=environ;
#endif
            auto base=game.parent_path();
#endif
            const auto& dir=directory();
            fs::create_directories(dir);
#ifndef _WIN32
            fs::permissions(dir,fs::perms::owner_all);
#endif
            for(auto file:{"status","confirm","stop","question","reading","silent.txt"})
                fs::remove(dir/file);
#ifdef _WIN32
            auto quote=[](const fs::path& path){return L"\""+path.wstring()+L"\"";};
            auto program=base/"BuzzNarrator.exe";
            auto cmd=quote(program);
            if(!fs::is_regular_file(program)){
                program=base/"piper-env/Scripts/python.exe";
                if(!fs::is_regular_file(program)){
                    if(auto local=_wgetenv(L"LOCALAPPDATA"))
                        program=fs::path(local)/"BuzzRecomp/Narrator/piper-env/Scripts/python.exe";
                }
                auto script=base/"narrator/piper_service.py";
                if(!fs::is_regular_file(program)||!fs::is_regular_file(script))
                    return fail("engine");
                cmd=quote(program)+L" -E -s -X utf8 "+quote(script);
            }
            cmd+=L" "+quote(dir)+L" "+quote(game)+L" "+std::to_wstring(GetCurrentProcessId());
            STARTUPINFOW startup{};
            startup.cb=sizeof(startup);
            PROCESS_INFORMATION child{};
            if(!CreateProcessW(program.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,base.c_str(),&startup,&child))
                return fail("engine");
            CloseHandle(child.hThread);
            process=child.hProcess;
#else
            auto program=(base/"BuzzNarrator").string();
            auto session=dir.string(), executable=game.string(), pid=std::to_string(getpid());
            char* args[]={program.data(),session.data(),executable.data(),pid.data(),nullptr};
            pid_t child;
            if(posix_spawn(&child,program.c_str(),nullptr,nullptr,args,env))
                return fail("engine");
            process=child;
#endif
            phase=checking;
            detail.clear();
            pollAt={};
        }catch(const std::exception&){fail("session");}
#endif
    }
    void poll(){
#ifndef __ANDROID__
        if(!process || Clock::now()<pollAt)return;
        pollAt=Clock::now()+std::chrono::milliseconds(125);
#ifdef _WIN32
        const bool finished=WaitForSingleObject(process,0)==WAIT_OBJECT_0;
#else
        const auto result=waitpid(process,nullptr,WNOHANG);
        const bool finished=result>0 || (result<0 && errno==ECHILD);
#endif
        if(phase!=stopping && (phase!=on || finished)){
            std::string line;
            if(std::getline(std::ifstream(directory()/"status"),line)){
                if(line.compare(0,4,"ASK ")==0 && phase==loading && !finished)return;
                const auto split=line.find(' ');
                auto code=line.substr(0,split);
                detail=line.substr(split+1);
                if(code=="ERROR")fail(detail);
                if(code=="ASK" && phase==checking)phase=consent;
                if(code=="BUSY")phase=loading;
                if(code=="READY" && !finished){
                    phase=on;
                    active.store(true);
                }
            }
        }
        if(finished){
#ifdef _WIN32
            CloseHandle(process);
#endif
            process=0;
            if(phase==stopping)phase=off;
            else if(phase!=error)fail("engine");
        }
#endif
    }
    std::string label()const{
        switch(phase){
        case checking:return "Checking game language...";
        case consent:return "Download required";
        case loading:return detail;
        case stopping:return "Stopping...";
        case on:return detail.empty()?"ON":"ON  "+detail;
        case error:return "OFF  [retry]";
        default:return "OFF";
        }
    }
};
}

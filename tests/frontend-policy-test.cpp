#ifndef PPU_NO_INLINE_LOADS
#define PPU_NO_INLINE_LOADS
#endif
#include "../port/recompiled/ppu_recomp.h"
#include "../ps3recomp/runtime/memory/vm.h"
#include "../port/frontend_policy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <string_view>

extern "C" {
uint8_t* vm_base=nullptr;
uint32_t ppu_vm_size=0,ppu_hle_inject_base=0;
vm_stack_alloc g_vm_stack_alloc{};
PPU_THREAD_LOCAL ppu_context* g_active_ctx=nullptr;
PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*)=nullptr;
uint8_t vm_read8(uint64_t a){assert(a<0x1000000);return vm_base[a];}
uint32_t vm_read32(uint64_t a){assert(a+4<=0x1000000);return uint32_t(vm_base[a])<<24|uint32_t(vm_base[a+1])<<16|uint32_t(vm_base[a+2])<<8|vm_base[a+3];}
}
static void write32(uint32_t a,uint32_t n){for(int i=3;i>=0;--i){vm_base[a+i]=uint8_t(n);n>>=8;}}
extern "C" void vm_write32(uint64_t a,uint32_t n){assert(a+4<=0x1000000);write32(uint32_t(a),n);}
static std::map<uint64_t,void(*)(ppu_context*)> hooks;
extern "C" void ppu_register_function(uint64_t pc,void(*fn)(ppu_context*)){hooks[pc]=fn;}
static int top=7,load_status=0,call_status=0,pushed=-1,calls=0;
static const char* chunk_name=nullptr;
static int chunks;
void func_0046B8F8(ppu_context* c){pushed=int(c->gpr[4]);}
void func_0046B388(ppu_context* c){c->gpr[3]=top;}
void func_0046B3A0(ppu_context* c){top=int(c->gpr[4]);}
void func_0047CD10(ppu_context* c){
    assert(g_active_ctx==c);
    assert(c->gpr[4]+c->gpr[5]==c->gpr[6]);
    if(chunks==1 && !strcmp(chunk_name,"@buzz-port/hide-psn-store"))
        chunk_name="@buzz-port/rounds";
    ++chunks;
    assert(!strcmp(reinterpret_cast<char*>(vm_base+c->gpr[6]),chunk_name));
    const std::string_view source(reinterpret_cast<char*>(vm_base+c->gpr[4]), c->gpr[5]);
    if(!strcmp(chunk_name,"@buzz-port/hide-psn-store")){
        assert(source.find("ShouldAllowAccessToDLC")!=std::string_view::npos);
    }else if(!strcmp(chunk_name,"@buzz-port/rounds")){
        assert(source.find("GetRoundQuestionPlanScriptName")!=std::string_view::npos);
    }else{
        assert(source.find("MainMenu_BuzzerTest_TooManyBuzzers")!=std::string_view::npos);
        assert(source.find("MainMenu_BuzzerTest_Instructions")!=std::string_view::npos);
    }
    ++top;c->gpr[3]=load_status;
}
void func_0046C3F0(ppu_context* c){assert(top==8&&c->gpr[4]==0&&c->gpr[5]==0&&c->gpr[6]==0);++calls;if(!call_status)--top;c->gpr[3]=call_status;}
int main(){
    vm_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x1000000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));assert(vm_base);
    g_vm_stack_alloc.next_addr=0xa00000;g_vm_stack_alloc.region_end=0xc00000;
    write32(0x833098,0x6e5980);write32(0x83f008,0x12b760);
    write32(0x10000+12,0x20000);write32(0x10000+8,0x20008);write32(0x20000,0x30000);write32(0x20004,4);
    const auto select_include=[](const char* name){
        memcpy(vm_base+0x30010,name,strlen(name)+1);
        return buzz_frontend_target_include(0x10000);
    };
    using Target=BuzzFrontendInclude;
    _putenv_s("BUZZ_TRACE_ROUNDS","");
    _putenv_s("BUZZ_OFFLINE","0");_putenv_s("BUZZ_HIDE_PSN_STORE","0");
    buzz_register_frontend_policy();assert(hooks.empty()&&buzz_frontend_needs_include());
    assert(select_include("NaviSliderMenu/Menu_Callbacks")==Target::menu);
    assert(select_include("BuzzerTest")==Target::buzzer_test);
    _putenv_s("BUZZ_OFFLINE","1");_putenv_s("BUZZ_HIDE_PSN_STORE","1");
    buzz_register_frontend_policy();assert(hooks.count(0x12b760)&&buzz_frontend_needs_include());
    ppu_context c{};c.gpr[3]=0x10000;hooks.at(0x12b760)(&c);assert(c.gpr[3]==1&&pushed==0);
    assert(select_include("NaviSliderMenu/Menu_Callbacks")==Target::menu);
    assert(select_include("Global/SCRIPTS/BuzzerTest.clu")==Target::buzzer_test);
    assert(select_include("InitNetworkConnection")==Target::none);
    for(auto target : {Target::menu, Target::buzzer_test}){
        for(int mode=0;mode<3;++mode){
            chunks=0;
            chunk_name=target==Target::menu ? "@buzz-port/hide-psn-store" : "@buzz-port/buzzer-test-exit";
            c={};for(unsigned r=0;r<32;++r)c.gpr[r]=r+1;c.lr=0x1234;const auto before=c;
            load_status=mode==1?3:0;call_status=mode==2?2:0;top=7;calls=0;
            ppu_context previous{};g_active_ctx=&previous;
            buzz_frontend_apply_policy(&c,0x10000,target);
            assert(top==7&&!memcmp(&before,&c,sizeof c)&&g_active_ctx==&previous&&calls==(mode==1?0:chunks)&&chunks==(target==Target::menu?2:1));
        }
    }
    assert(select_include("Generated/RoundSetup")==Target::registration);
    assert(select_include("QuizSupportCode_Rounds")==Target::questions);
    assert(select_include("AnswerBarSupport")==Target::rounds);
    assert(select_include("NaviSliderMenu/Menus/MenuBranch_Home.clu")==Target::rounds);
    const auto message=[&](const char* path,int argc=1){
        write32(0x10008,0x20000+argc*8);
        write32(0x20000,0x30000);write32(0x20004,4);
        return select_include(path);
    };
    assert(message("@buzz/trace")==Target::one_result);
    assert(vm_read32(0x20000)==0);
    _putenv_s("BUZZ_TRACE_ROUNDS","1");
    buzz_register_frontend_policy();
    assert(message("@buzz/trace")==Target::one_result);
    assert(vm_read32(0x20000)==0x3f800000);
    assert(message("@buzz/log/resource/picture")==Target::consumed);
    write32(0x20008,0x41880000);write32(0x2000c,3); // flags 17
    write32(0x20010,0x40400000);write32(0x20014,3); // three questions
    assert(message("@buzz/add/p103PackGame4p/1/FastestFingerFirst",3)==Target::consumed);
    assert(message("@buzz/start/p103PackGame4p")==Target::consumed);
    assert(message("@buzz/round/1/fastestfingerfirst",2)==Target::two_results);
    assert(vm_read32(0x20000)==0x41880000&&vm_read32(0x20008)==0x40400000);
    assert(message("@buzz/seen/6010300001")==Target::one_result&&vm_read32(0x20000)==0);
    assert(message("@buzz/seen/6010300002")==Target::one_result&&vm_read32(0x20000)==0);
    assert(message("@buzz/seen/6010300001")==Target::one_result&&vm_read32(0x20000)==0x3f800000);
    assert(message("@buzz/reset")==Target::consumed);
    assert(message("@buzz/seen/6010300001")==Target::one_result&&vm_read32(0x20000)==0);
    assert(message("@buzz/start/p104PackGame4p")==Target::consumed);
    assert(message("@buzz/round/1/fastestfingerfirst",2)==Target::two_results);
    assert(vm_read32(0x20000)==0&&vm_read32(0x20008)==0);
    // Both plans have the same first round, with opposite reveal settings.
    for (const auto* path : {"@buzz/add/p103PackGame4p/1/PointBuilder",
                             "@buzz/add/p103PackGame8p/1/PointBuilder"}) {
        write32(0x20008,strstr(path,"4p") ? 0x41900000 : 0x40000000); // picture + gradual, picture
        write32(0x2000c,3);
        write32(0x20010,0x3f800000);write32(0x20014,3);
        assert(message(path,3)==Target::consumed);
    }
    for (const auto* path : {"@buzz/start/p103PackGame4p", "@buzz/start/p103PackGame8p",
                             "@buzz/start/p103PackGame4p"}) {
        assert(message(path)==Target::consumed);
        assert(message("@buzz/round/1/pointbuilder",2)==Target::two_results);
        assert(vm_read32(0x20000)==(strstr(path,"4p") ? 0x41900000 : 0x40000000));
        assert(vm_read32(0x20008)==0x3f800000);
    }
    puts("PASS: pack registration, launch, round lookup, duplicate detection and replay reset");
    namespace fs=std::filesystem;
    const auto cwd=fs::current_path();
    const auto tmp=fs::temp_directory_path()/("buzz-mods-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(tmp));
    fs::current_path(tmp);
    assert(fs::create_directories("mods/example"));
    std::ofstream("mods/example/info")<<"Example\n1.0.0\n\n";
    std::ofstream("mods/example/gameplay.lua")<<"return true";
    _putenv_s("BUZZ_NO_MODS","1");
    buzz_register_frontend_policy();
    assert(message("QuizSupportCode_OverTheEdge")==Target::none);
    _putenv_s("BUZZ_NO_MODS","");
    buzz_register_frontend_policy();
    assert(message("QuizSupportCode_OverTheEdge")==Target::eliminator);
    assert(message("Global/SCRIPTS/EliminatorRound.clu")==Target::eliminator);
    assert(message("QuizSupportCode_PieFight")==Target::pie);
    assert(message("QuestionTabSupport")==Target::round_support);
    assert(message("QuizSupportCode_PointStealer")==Target::round_support);
    assert(message("Global/SCRIPTS/PassTheBombRound.clu")==Target::round_support);
    assert(message("QuizSupportCode_EightPlayerCameras")==Target::round_support);
    assert(message("ProEliminatorRound")==Target::none);
    fs::current_path(cwd);
    fs::remove_all(tmp);
    hooks.clear();write32(0x83f008,0);buzz_register_frontend_policy();assert(hooks.empty()&&!buzz_frontend_needs_include());
    VirtualFree(vm_base,0,MEM_RELEASE);vm_base=nullptr;
    puts("PASS: frontend options/version guard, offline boolean ABI, script selection, context/stack/error preservation");
}

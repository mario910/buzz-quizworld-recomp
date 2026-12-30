#ifndef PPU_NO_INLINE_LOADS
#define PPU_NO_INLINE_LOADS
#endif
#include "../port/recompiled/ppu_recomp.h"
#include "../ps3recomp/runtime/memory/vm.h"
#include "../port/frontend_policy.h"
#include "../port/studio_graphics.h"
#include "../port/mod_catalog.h"
#include "../port/round_caption.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "../port/round_caption_mesh.h"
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
void func_002C51E0(ppu_context* c){
    assert(c==g_active_ctx && c->gpr[3]==0x0bd9d0fe);
    c->gpr[3]=0x36000;
}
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
    }else if (!strcmp(chunk_name,"@buzz-port/round-packages")){
        assert(source.find("Generated/BuzzRoutes")!=std::string_view::npos);
        assert(source.find("GetCurrentRoundPackageInfo = route")!=std::string_view::npos);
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
    buzz_caption::Mesh mesh;
    for(const auto* title:{"Top Rank","Wysoko notowani","Fakt czy fikcja","Fact or Fiction",
                           "Przegrany odpada","Higher Lower",u8"\u017b\u00f3\u0142\u0107",u8"Категорія",u8"Σωστό ή λάθος"}){
        assert(mesh.build(title));
        for(auto f:mesh.front){
            assert(f.a.y<f.d.y);
            assert(std::isfinite(f.a.x) && std::isfinite(f.b.x));
        }
    }
    if(std::filesystem::exists("C:/Windows/Fonts/YuGothB.ttc"))assert(mesh.build(u8"ランキング"));
    if(std::filesystem::exists("C:/Windows/Fonts/msyhbd.ttc"))assert(mesh.build(u8"排行榜"));
    if(std::filesystem::exists("C:/Windows/Fonts/malgunbd.ttf"))assert(mesh.build(u8"순위 맞히기"));
    assert(!mesh.build("") && !mesh.build("\xc4"));
    vm_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0xc0030000,MEM_RESERVE,PAGE_READWRITE));assert(vm_base);
    assert(VirtualAlloc(vm_base,0x1000000,MEM_COMMIT,PAGE_READWRITE));
    auto* face=vm_base+0xc0010000u;
    assert(VirtualAlloc(face,131072,MEM_COMMIT,PAGE_READWRITE));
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
#ifdef BUZZ_EXPERIMENTAL_VULKAN
    assert(!buzz::studio_menu_requested.load());
    select_include("NaviSliderMenu/Menu_Instance");
    assert(buzz::studio_menu_requested.load());
#endif
    assert(select_include("NaviSliderMenu/Menu_Callbacks")==Target::menu);
    assert(select_include("BuzzerTest")==Target::buzzer_test);
    _putenv_s("BUZZ_OFFLINE","1");_putenv_s("BUZZ_HIDE_PSN_STORE","1");
    buzz_register_frontend_policy();assert(hooks.count(0x12b760)&&buzz_frontend_needs_include());
    ppu_context c{};c.gpr[3]=0x10000;hooks.at(0x12b760)(&c);assert(c.gpr[3]==1&&pushed==0);
    assert(select_include("NaviSliderMenu/Menu_Callbacks")==Target::menu);
    assert(select_include("Global/SCRIPTS/BuzzerTest.clu")==Target::buzzer_test);
    assert(select_include("InitNetworkConnection")==Target::none);
    assert(select_include("RoundPackageFunctions")==Target::round_packages);
    assert(select_include("QuizSupportCode_RoundChoice.clu")==Target::round_packages);
    assert(select_include("@buzz-port/remember-round")==Target::remember);
    assert(select_include("@buzz-port/recall-round")==Target::recall);
    assert(select_include("@buzz-port/rounds")==Target::builtin);
    {
        auto& m=buzz_mods::catalog["example"];
        m.enabled=true;
        m.settings.push_back({"tips","Tips",true});
        auto& child=buzz_mods::catalog["child"];
        child.enabled=true;
        child.deps={"example"};
        assert(buzz_mods::activate("child",0));
        assert(buzz_mods::query("child",""));
        assert(buzz_mods::query("example","tips"));
        assert(!buzz_mods::query("example","missing"));
        auto& disabled=buzz_mods::catalog["disabled"];
        disabled.deps={"disabled"};
        assert(!buzz_mods::activate("disabled",0));
        disabled.enabled=true;
        assert(!buzz_mods::activate("disabled",0)); // Cycle
        assert(!buzz_mods::query("disabled",""));
    }
    assert(select_include("@buzz-port/reaction")==Target::reaction);
    assert(select_include("@buzz-port/scene")==Target::scene);
    assert(select_include("@buzz-port/audio")==Target::audio);
    assert(select_include("@buzz-port/disc")==Target::disc);
    assert(select_include("@buzz-port/caption")==Target::caption);
    {
        ppu_context guest{};
        write32(0x10008,0x20010);write32(0x20008,0x34000);write32(0x2000c,4);
        write32(0x3400c,7);memcpy(vm_base+0x34010,"TopRank",8);
        auto invoke=[&](Target operation){
            guest.gpr[3]=0x10000;
            assert(buzz_frontend_route_call(&guest,0x10000,operation));
            assert(guest.gpr[3]==1);
            return pushed;
        };
        auto queryMod=[&] {
            assert(select_include("@buzz-port/mod")==Target::one_result);
            assert(vm_read32(0x10008)==0x20008 && vm_read32(0x20004)==1);
            const auto enabled=vm_read32(0x20000);
            write32(0x20000,0x30000);write32(0x20004,4);write32(0x10008,0x20010);
            return enabled;
        };
        assert(!queryMod());
        memcpy(vm_base+0x34010,"example",8);
        assert(queryMod());
        memcpy(vm_base+0x34010,"TopRank",8);
        assert(!invoke(Target::disc));
        guest.gpr[2]=0x855c28;write32(0x840960,0x16892c);
        write32(0x36004,0x0bd9d0fe);write32(0x36020,0x86010200);
        write32(0x36028,0x02000200);write32(0x3602c,0x00010000);
        write32(0x36010,0x10000);write32(0x36034,0x10000);
        memset(face,42,131072);
        assert(!invoke(Target::disc) && face[0]==42);
        // Run against the same BC1 faces as the official archive.
        namespace fs=std::filesystem;
        const auto cwd=fs::current_path();
        const auto root=fs::temp_directory_path()/("buzz-face-"+std::to_string(GetCurrentProcessId()));
        assert(fs::create_directory(root));
        fs::current_path(root);
        const std::string id="buzz.classic-expansion";
        fs::create_directories(buzz_mods::folder(id));
        fs::copy_file(cwd/"mods/classic-rounds/discs.bc1",buzz_mods::folder(id)/"discs.bc1");
        auto& library=buzz_mods::catalog[id];
        library.active=library.library=library.legacyDefault=true;
        library.discs={"TopRank","FactOrFiction","HigherLower","AllThatApply","PointStealer",
                       "Globetrotter","Rollover","Virus","PicturePerfect",
                       "TuneWarp","WatchIt","NameThatTune","NameThatArtist"};
        library.pinned={"buzzpointstealerroundstart.clu","buzzclassictoprank.clu","buzzclassicfactorfiction.clu",
                        "buzzclassichigherlower.clu","buzzallthatapplyroundstart.clu","bcl-mx_tr.sdi",
                        "bcl-bl_wso.rsf","bcl-mx_fof.sdi","bqc-mx_music_ata.sdi","bqc-mx_default_ps.sdi",
                        "bqc-rb_music_ata.sdi","bqc-bl_ata_clock.rsf","bqc-bl_ps.rsf","bqc-rb_tvcinema_ps.sdi"};
        buzz_mods::order.push_back(id);

        assert(invoke(Target::disc) && face[0]==255);
        assert(invoke(Target::disc));
        write32(0x10008,0x20018);write32(0x20010,0x40600000);write32(0x20014,3);
        assert(!invoke(Target::caption));
        buzz_caption::available=true;
        assert(invoke(Target::caption));
        auto frame=buzz_caption::snapshot();
        assert(frame.title=="TopRank" && frame.seconds==3.5f);
        write32(0x10008,0x20010);write32(0x3400c,0);vm_base[0x34010]=0;
        assert(invoke(Target::disc) && buzz_caption::snapshot().title.empty());
        for(unsigned i=0;i<131072;i++)assert(face[i]==42);
        unsigned previous=0;
        for(const char* type:{"AllThatApply","PointStealer","TopRank","Virus","Rollover","FactOrFiction","HigherLower","PicturePerfect","Globetrotter"}){
            write32(0x3400c,uint32_t(strlen(type)));memcpy(vm_base+0x34010,type,strlen(type)+1);
            assert(invoke(Target::disc) && face[0]==255);
            constexpr unsigned center=(64*128+64)*8;
            const unsigned color=face[center+2]+256u*face[center+3];
            assert(color!=previous);
            previous=color;
            write32(0x3400c,0);vm_base[0x34010]=0;
            assert(invoke(Target::disc));
            for(unsigned i=0;i<131072;i++)assert(face[i]==42);
        }
        fs::current_path(cwd);
        fs::remove_all(root);
        write32(0x10008,0x20008);
    }
    const auto route=[&](uint32_t L, Target operation, const char* subject, const char* kind, unsigned slots=8){
        const char* args[]={"route",subject,kind,operation==Target::remember?"first":"AllThatApply","PointStealer",
                            "TopRank","FactOrFiction","HigherLower","Globetrotter","Rollover","Virus","PicturePerfect",
                            "TuneWarp","WatchIt","NameThatTune","NameThatArtist"};
        unsigned count=operation==Target::remember?4:slots;
        const uint32_t base=L+0x80;
        write32(L+12,base);write32(L+8,base+count*8);
        for(unsigned i=0;i<count;++i){
            const auto ptr=L+0x100+i*0x80;
            write32(base+i*8,ptr);write32(base+i*8+4,4);
            write32(ptr+12,uint32_t(strlen(args[i])));
            memcpy(vm_base+ptr+16,args[i],strlen(args[i])+1);
        }
        ppu_context guest{};guest.gpr[3]=L;
        assert(buzz_frontend_route_call(&guest,L,operation));
        assert(guest.gpr[3]==(operation==Target::recall?1u:0u));
        return top;
    };
    route(0x40000,Target::remember,"pack0150/q","PointStealer");
    assert(route(0x50000,Target::recall,"pack0150/q","")==5);
    route(0x40000,Target::remember,"pack0150/q","TopRank");
    assert(route(0x50000,Target::recall,"pack0150/q","")==6);
    route(0x40000,Target::remember,"pack0150/q","FactOrFiction");
    assert(route(0x50000,Target::recall,"pack0150/q","")==7);
    route(0x40000,Target::remember,"pack0150/q","HigherLower");
    assert(route(0x50000,Target::recall,"pack0150/q","")==8);
    unsigned slot=9;
    for(const char* type:{"Globetrotter","Rollover","Virus","PicturePerfect",
                          "TuneWarp","WatchIt","NameThatTune","NameThatArtist"}){
        route(0x40000,Target::remember,"pack0150/q",type);
        assert(route(0x50000,Target::recall,"pack0150/q","",16)==slot);
        ++slot;
    }
    // The internal mount ID is assigned by the game, NOT the DLC number.
    const uint32_t h=0x70000;
    auto resolve=[&](const char* path,unsigned filter,unsigned type,unsigned selected){
        memcpy(vm_base+h+0x400,path,strlen(path)+1);
        write32(h+0x508,type);write32(h+0x504,filter);
        ppu_context ctx{};ctx.gpr[3]=h;ctx.gpr[4]=selected;
        buzz_frontend_resolve_round_resource(&ctx,[](ppu_context* c){
            const auto f=vm_read32(c->gpr[3]+0x504);
            c->gpr[5]=f;
            c->gpr[3]=c->gpr[4]?0x71000:0;
            write32(0x7101c,uint32_t(c->gpr[4]));
        });
        return ctx.gpr[5];
    };
    assert(resolve("Generated/BuzzRoutes0150.clu",0xffff,6,4097)==0xffff);
    assert(resolve("BuzzPointStealerRoundStart.clu",0xffff,6,4097)==4097);
    assert(resolve("BuzzPointStealerRoundStart.clu",0xffff,6,0)==4097&&vm_read32(h+0x504)==0xffff);
    assert(resolve("BuzzClassicTopRank.clu",0xffff,6,4097)==4097);
    assert(resolve("BuzzClassicFactOrFiction.clu",0xffff,6,4097)==4097);
    assert(resolve("BuzzClassicHigherLower.clu",0xffff,6,4097)==4097);
    assert(resolve("BuzzAllThatApplyRoundStart.clu",312,6,312)==312);
    assert(resolve("BCL-MX_TR.sdi",0xffff,15,4097)==4097);
    assert(resolve("BCL-BL_WSO.rsf",0xffff,8,4097)==4097);
    assert(resolve("BCL-MX_FOF.sdi",0xffff,15,4097)==4097);
    assert(resolve("BCL-MX_FC.sdi",0xffff,5,0)==0xffff);
    assert(resolve("BQC-MX_music_ATA.sdi",0xffff,15,4097)==4097);
    assert(resolve("BQC-MX_Default_PS.sdi",0xffff,15,4097)==4097);
    assert(resolve("BQC-RB_music_ATA.sdi",0xffff,5,4097)==4097);
    assert(resolve("BQC-BL_ATA_Clock.rsf",0xffff,8,4097)==4097);
    assert(resolve("BQC-BL_PS.rsf",312,8,312)==312);
    assert(resolve("BQC-RB_Default_FC.sdi",0xffff,5,0)==0xffff);
    assert(resolve("BQC-RB_Custom_ATA.sdi",0xffff,5,0)==0xffff);
    assert(resolve("stock.clu",0xffff,6,0)==0xffff);
    assert(resolve("BuzzPointStealerRoundStart.clu",0xffff,5,0)==0xffff);
    assert(resolve("Generated/BuzzRoutes0151.clu",0xffff,6,4098)==0xffff);
    route(0x40000,Target::remember,"pack0151/q","PointStealer");
    assert(resolve("BuzzPointStealerRoundStart.clu",0xffff,6,4098)==4098);
    assert(resolve("BQC-RB_TVCinema_PS.sdi",0xffff,5,4098)==4098);
    assert(resolve("BQC-BL_PS.rsf",0xffff,8,4098)==4098);
    route(0x40000,Target::remember,"pack0151/q","");
    assert(route(0x50000,Target::recall,"pack0151/q","")==3);
    route(0x50000,Target::remember,"pack0150/q","AllThatApply");
    assert(route(0x60000,Target::recall,"pack0150/q","")==4);
    route(0x60000,Target::remember,"pack0150/q","");
    assert(route(0x50000,Target::recall,"pack0150/q","")==3);
    assert(resolve("BuzzPointStealerRoundStart.clu",0xffff,6,0)==0xffff);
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
    write32(0x20008,0x34000);write32(0x2000c,4);
    write32(0x3400c,20);memcpy(vm_base+0x34010,"60103000016010300002",20);
    assert(message("@buzz/pool/p103_music/1",2)==Target::consumed);
    assert(message("@buzz/minimum/p103_music/1",2)==Target::two_results);
    assert(vm_read32(0x20000)==0 && vm_read32(0x20008)==0x40000000);
    assert(message("@buzz/pick/6010300002")==Target::one_result);
    assert(message("@buzz/minimum/p103_music/1",2)==Target::two_results);
    assert(vm_read32(0x20000)==0x3f800000);
    assert(message("@buzz/start/p104PackGame4p")==Target::consumed);
    assert(message("@buzz/plays/6010300001")==Target::one_result && vm_read32(0x20000)==0);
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

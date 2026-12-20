// Game-specific frontend policy applied to the original scripts at runtime.
#include "ppu_recomp.h"
#include "frontend_policy.h"
#include "builtin_rounds.h"
#include "mod_catalog.h"
#include "round_caption.h"
#include "globe_audio.h"
#include "../ps3recomp/runtime/memory/vm.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <map>
#include <mutex>
#include <string>
#ifdef BUZZ_ROUND_VOICES
void buzz_round_voice(unsigned, const std::string&, const std::string&);
#endif

extern "C" {
void ppu_register_function(uint64_t,void(*)(ppu_context*));
extern vm_stack_alloc g_vm_stack_alloc;
extern PPU_THREAD_LOCAL ppu_context* g_active_ctx;
extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
}
namespace {
bool offline=false,hide_store=false;
uint32_t script_memory=0;
std::mutex route_mutex;
// One title process, but separate Lua VMs for the frontend and RoundEnd.
// Values select an existing Lua argument; no guest string pointer is retained.
std::map<std::string, unsigned> round_routes;
std::map<unsigned, uint32_t> round_mounts;
unsigned active_round_pack=0;
unsigned pack_number(const char* p){
    unsigned value=0;
    for(unsigned i=0;i<4;++i){
        if(p[i]<'0'||p[i]>'9')return 0;
        value=value*10+unsigned(p[i]-'0');
    }
    return value;
}
constexpr char store_policy[]=
    "assert(Menu and Menu.Callbacks, 'Buzz port: missing menu callbacks')\n"
    "Menu.Callbacks.ShouldAllowAccessToDLC = function() return false end\n";

// Only newly exported mixed-format packs opt in via their registered 4p game
// name. Other DLC, All Packs, rematches of stock games and online tickets keep
// their own design. Do not modify the menu's reusable argument table.
constexpr char pack_design_policy[]=R"lua(
local callbacks = Menu and Menu.Callbacks
if not callbacks or not callbacks.SetGameLaunch or callbacks.SetGameLaunch == callbacks.BuzzPackDesignLaunch then return end
local launch = callbacks.SetGameLaunch
callbacks.SetGameLaunch = function(item, args, ...)
    if type(args) == 'table' and args[1] == 'GAMEPLAN_PACK_4P' and type(args[2]) == 'string' then
        local number = string.match(string.lower(args[2]), '^p(%d+)qtvpackgame4p$')
        if number then
            local copy = {}
            for k, v in pairs(args) do copy[k] = v end
            copy[1] = 'GAMEPLAN_BUZZ_QTV_' .. number
            args = copy
        end
    end
    return launch(item, args, ...)
end
callbacks.BuzzPackDesignLaunch = callbacks.SetGameLaunch
)lua";

// The two-set warning replaces the body text when the second receiver appears.
// Reuse both localized strings at that transition and leave device mapping to Lua.
constexpr char buzzer_test_policy[]=R"lua(
local tester = assert(BuzzerTester, 'Buzz port: missing buzzer tester')
if tester.buzzPortExitHintInstalled then return end
local check = assert(tester.CheckForBuzzerMovement)
tester.CheckForBuzzerMovement = function()
    local previous = tester.NumBuzzersInserted
    local ready = check()
    if previous < 2 and tester.NumBuzzersInserted >= 2 then
        local warning = Text.GetTextFromNamedString('MainMenu_BuzzerTest_TooManyBuzzers')
        local exitHint = Text.GetTextFromNamedString('MainMenu_BuzzerTest_Instructions')
        Text.SetTextString(warning .. '\n' .. exitHint, tester.buzzTestBodyHandle)
    end
    return ready
end
tester.buzzPortExitHintInstalled = true
)lua";

struct LuaChunk {
    const char* source;
    uint32_t length;
    const char* name;
    uint32_t address = 0;
};
// RoundEnd starts a fresh Lua environment. In particular it must unload
// exactly the QAK that Frontend3 loaded. Read the selected DLC's own mapping
// (not its registration script, which mutates game plans). Ordinary games
// and non-Studio packs retain the stock (file, directory) pair.
constexpr char round_packages_policy[]=R"lua(
if BuzzPortRoundRoutingInstalled then return end
local tried = {}
local function route(info, name, nextRound)
    return function(index)
        local file, pack = info(index)
        if type(pack) ~= 'string' or type(file) ~= 'string' then return file, pack end
        local id = string.match(string.upper(pack), '^PACK(%d%d%d%d)$')
        if not id then return file, pack end
        local key = string.lower(pack .. '/' .. file)
        local kind
        if nextRound then kind = name()
        else kind = IncludeScript('@buzz-port/recall-round', key, '', 'AllThatApply', 'PointStealer',
                                  'TopRank', 'FactOrFiction', 'HigherLower', 'Globetrotter', 'Rollover', 'Virus', 'PicturePerfect') end
        local ordinary = file
        if kind == 'AllThatApply' or kind == 'PointStealer' or kind == 'TopRank' or
           kind == 'FactOrFiction' or kind == 'HigherLower' or kind == 'Globetrotter' or
           kind == 'Rollover' or kind == 'Virus' or kind == 'PicturePerfect' then
            if not tried[id] then
                tried[id] = true
                IncludeScript('Generated/BuzzRoutes' .. id)
            end
            local routes = BuzzPackRoundFiles and BuzzPackRoundFiles[key]
            if routes then file = routes[kind] or file end
        end
        if nextRound then IncludeScript('@buzz-port/remember-round', key, file ~= ordinary and kind or '',
                                       index == 1 and 'first' or '') end
        return file, pack
    end
end
GetCurrentRoundPackageInfo = route(GetCurrentRoundPackageInfo, GetCurrentRoundName, false)
GetNextRoundPackageInfo = route(GetNextRoundPackageInfo, GetNextRoundName, true)
BuzzPortRoundRoutingInstalled = true
BuzzPackRoutingInstalled = true
)lua";
LuaChunk round_packages{round_packages_policy, sizeof(round_packages_policy)-1, "@buzz-port/round-packages"};
const std::string store_and_design = std::string(store_policy) + pack_design_policy;
LuaChunk store{store_and_design.c_str(), uint32_t(store_and_design.size()), "@buzz-port/hide-psn-store"};
LuaChunk pack_design{pack_design_policy, sizeof(pack_design_policy)-1, "@buzz-port/pack-design"};
LuaChunk buzzer_test{buzzer_test_policy, sizeof(buzzer_test_policy)-1, "@buzz-port/buzzer-test-exit"};

bool option(const char* name){
    const auto value=getenv(name);
    if(!value)return true;
    if(!strcmp(value,"0"))return false;
    if(!strcmp(value,"1"))return true;
    fprintf(stderr,"[frontend] %s must be 0 or 1\n",name);std::exit(2);
}
void drain(ppu_context* c){while(g_trampoline_fn){auto fn=g_trampoline_fn;g_trampoline_fn=nullptr;fn(c);}}
void no_np_account(ppu_context* c){
    // Lua C ABI: one boolean result, not a fake successful PSN login.
    c->gpr[4]=0;func_0046B8F8(c);drain(c);c->gpr[3]=1;
    static bool logged=false;if(!logged){logged=true;fprintf(stderr,"[frontend] offline: Network.HasUserNpAccount=false (normal no-account boot path)\n");}
}
}
// The buzzer material uses a 512x512 BC1 face. Only the artwork changes,
// the game's bumper owns the bevel, lights, particles and camera.
static bool disc_pixel(unsigned kind,int x,int y){
    const int r=x*x+y*y;
    if(kind==6) return r<132*132 && (r>116*116 || std::abs(y)<8 || std::abs(std::abs(y)-64)<7 ||
                           std::abs(x)<7 || std::abs(3*x*x+y*y-14600)<2000);
    if(kind==7) return (std::abs(x)<115 && y>20 && y<117 && (y-20)%36<25) ||
                         (r+120*y+3600<68*68 && (r+120*y+3600>51*51 || std::abs(x)<9 || std::abs(y+60)<9));
    if(kind==8) return (r<81*81 && (x+28)*(x+28)+(y+19)*(y+19)>17*17 &&
                        (x-25)*(x-25)+(y-26)*(y-26)>21*21) ||
                        (r<131*131 && (std::min)({std::abs(x),std::abs(y),std::abs(std::abs(x)-std::abs(y))})<(r>111*111?19:10));
    if(kind==9) return std::abs(x)<146 && std::abs(y)<110 && (x+146)%74<64 && (y+110)%74<64 &&
                         !(x>76 && y<-40);
    if(kind==1){
        const int ax=std::abs(x);
        return (ax<39 && y>=-115 && y<=100) ||
               (ax>=51 && ax<=129 && y>=(x<0?-50:0) && y<=100);
    }
    if(kind==2){
        if(x>0) return std::abs(y)<72 && std::abs(x-85)<72 &&
                       std::abs(std::abs(x-85)-std::abs(y))<25;
        return x>=-167 && x<-4 && std::abs(y-(x<-99?x+148:-1.35*(x+99)+49))<28;
    }
    if(kind==4){ // Two checked answers.
        const int row=y+(y<0?72:-72);
        const bool tick=x>=-147 && x<=-32 && std::abs(row-(x<-107?x+139:-1.05*(x+107)+32))<20;
        return tick || (x>=-2 && x<=147 && std::abs(row)<16);
    }
    if(kind==5){ // A point token moving from one player to the other.
        const int r=(x-52)*(x-52)+y*y;
        return (r>=94*94 && r<=124*124) ||
               (std::abs(x-52)<56 && std::abs(y)<17) ||
               (std::abs(x-52)<17 && std::abs(y)<56) ||
               (x<=-94 && x>=(std::abs(y)<15?-178:-150) &&
                (std::abs(y)<15 || std::abs(std::abs(y)-58)<14));
    }
    if(x>0){x=-x;y=-y;}
    const int dx=std::abs(x+85);
    return (dx<29 && y>=-55 && y<=113) || (y>=-122 && y<-28 && dx<(y+122)*.8);
}
static void draw_disc(unsigned kind,unsigned char* dst){
    const int rgb[][3]={{0,0,0},{15,99,220},{152,41,194},{14,168,88},{236,86,10},{12,138,182},{0,144,167},{245,151,9},{99,178,35},{124,60,208}};
    for(int y=-256;y<256;y+=4)for(int x=-256;x<256;x+=4){
        const int edge=(x*x+y*y)/470;
        const int glow=(std::max)(0,100-((x+44)*(x+44)+(y+127)*(y+127))/195);
        auto channel=[&](int i){return (std::min)(255,rgb[kind][i]*(280-edge)/256+glow);};
        const unsigned color=(channel(0)>>3)<<11 | (channel(1)>>2)<<5 | (channel(2)>>3);
        *dst++=255;*dst++=255;*dst++=static_cast<unsigned char>(color);*dst++=static_cast<unsigned char>(color>>8);
        for(int j=0;j<4;j++){
            unsigned mask=0;
            for(int i=0;i<4;i++)
                if(!disc_pixel(kind,x+i,y+j))mask|=1u<<(2*i);
            *dst++=static_cast<unsigned char>(mask);
        }
    }
}
// BCES00647 1.02: use the same texture lookup as the bumper at 0x8bfa0.
// Only borrow the FF face between Initialise and EndRoundBumpers. Never
// retain a guest address across scene changes or modify an on-disk asset.
static bool classic_disc(ppu_context* call,unsigned kind){
    if(uint32_t(call->gpr[2])!=0x855c28 || vm_read32(0x840960)!=0x16892c)return false;
    constexpr uint32_t face=0x0bd9d0fe; // BZ9_RB_ROUNDICON_FF.GTF
    call->gpr[3]=face;call->gpr[4]=1;call->gpr[5]=0;
    func_002C51E0(call);drain(call);
    const uint32_t tex=uint32_t(call->gpr[3]);
    if(!tex || vm_read32(tex+4)!=face || vm_read32(tex+32)!=0x86010200 ||
       vm_read32(tex+40)!=0x02000200 || vm_read32(tex+44)!=0x00010000)return false;
    const auto offset=vm_read32(tex+52);
    if(!offset || offset>0x0ffe0000 || offset!=vm_read32(tex+16))return false;
    auto* data=vm_base+0xc0000000u+offset;
    static unsigned char original[131072],replacement[131072];
    static bool borrowed=false;
    const bool ours=borrowed && !memcmp(data,replacement,sizeof(replacement));
    if(!kind){
        if(ours)memcpy(data,original,sizeof(original));
        borrowed=false;
        return ours;
    }
    if(!ours)memcpy(original,data,sizeof(original));
    draw_disc(kind,replacement);
    memcpy(data,replacement,sizeof(replacement));
    borrowed=true;
    return true;
}
static const std::string round_code = std::string(roundBumperScript) + builtinPrelude +
    builtinDispatch + classicScript + "\nend\n";
static LuaChunk builtin{round_code.c_str(),uint32_t(round_code.size()),"@buzz-port/rounds"};
static void run_chunk(ppu_context* original,uint32_t L,const LuaChunk& chunk);
bool buzz_frontend_needs_include(){return script_memory!=0;}
bool buzz_frontend_route_call(ppu_context* c, uint32_t L, BuzzFrontendInclude target){
    if(target==BuzzFrontendInclude::builtin){
        run_chunk(c,L,builtin);
        c->gpr[3]=0;
        return true;
    }
    if(target==BuzzFrontendInclude::mod){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        auto arg=[&](uint32_t slot)->std::string{
            if(slot>=top || vm_read32(slot+4)!=4)return {};
            const auto str=vm_read32(slot);
            if(!str || vm_read32(str+12)>60)return {};
            return std::string(reinterpret_cast<const char*>(vm_base+str+16),vm_read32(str+12));
        };
        c->gpr[4]=buzz_mods::query(arg(base+8),arg(base+16));
        func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target==BuzzFrontendInclude::globe || target==BuzzFrontendInclude::travel){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        auto text=[&](uint32_t slot)->std::string {
            if(slot>=top || vm_read32(slot+4)!=4)return {};
            const auto arg=vm_read32(slot);
            if(!arg || vm_read32(arg+12)>512)return {};
            return std::string(reinterpret_cast<const char*>(vm_base+arg+16),vm_read32(arg+12));
        };
        if(target==BuzzFrontendInclude::travel){
            const auto event=text(base+16);
            if(event=="speaking"){
                c->gpr[4]=buzz_globe::speaking.load();
                func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
            }
            buzz_globe::playAudio(text(base+8),event,text(base+24));
            c->gpr[3]=0;
            return true;
        }
        buzz_globe::Frame frame;
        if(buzz_caption::available && top>=base+32 && vm_read32(base+28)==3){
            const uint32_t bits=vm_read32(base+24);
            memcpy(&frame.seconds,&bits,sizeof(bits));
            if(frame.seconds>=-2 && frame.seconds<=6){
                frame.source=text(base+8);
                frame.destination=text(base+16);
                for(unsigned i=0;i<4;i++)frame.options[i]=text(base+32+i*8);
            }
        }
        c->gpr[4]=frame.active();
        buzz_globe::publish(std::move(frame));
        func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target==BuzzFrontendInclude::caption){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        bool ok=false;
        if(top==base+24 && vm_read32(base+12)==4 && vm_read32(base+20)==3){
            const auto arg=vm_read32(base+8);
            const uint32_t bits=vm_read32(base+16);
            float seconds;
            memcpy(&seconds,&bits,sizeof(seconds));
            if(arg && vm_read32(arg+12)<=128u)
                ok=buzz_caption::update(reinterpret_cast<const char*>(vm_base+arg+16),seconds);
        }
        c->gpr[4]=ok;func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target==BuzzFrontendInclude::disc){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        const auto slot=base+8;
        unsigned kind=0;
        if((top==base+16 || top==base+32) && vm_read32(slot+4)==4){
            const auto arg=vm_read32(slot);
            if(arg && vm_read32(arg+12)<=16){
                const auto* name=reinterpret_cast<const char*>(vm_base+arg+16);
                kind=!strcmp(name,"TopRank")?1:!strcmp(name,"FactOrFiction")?2:!strcmp(name,"HigherLower")?3:
                     !strcmp(name,"AllThatApply")?4:!strcmp(name,"PointStealer")?5:
                     !strcmp(name,"Globetrotter")?6:!strcmp(name,"Rollover")?7:
                     !strcmp(name,"Virus")?8:!strcmp(name,"PicturePerfect")?9:0;
            }
        }
        auto call=*c;auto* prev=g_active_ctx;g_active_ctx=&call;
        buzz_caption::update("",0);
        const bool ok=classic_disc(&call,kind);
#ifdef BUZZ_ROUND_VOICES
        if(!kind) buzz_round_voice(0,{}, {});
        else if(ok && top==base+32 && vm_read32(base+20)==4){
            auto text=[](uint32_t pos)->std::string{
                if(vm_read32(pos+4)!=4)return {};
                auto arg=vm_read32(pos);
                if(!arg || vm_read32(arg+12)>128)return {};
                return std::string(reinterpret_cast<const char*>(vm_base+arg+16),vm_read32(arg+12));
            };
            buzz_round_voice(kind,text(base+16),text(base+24));
        }
#endif
        g_active_ctx=prev;
        c->gpr[4]=ok;func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target!=BuzzFrontendInclude::remember && target!=BuzzFrontendInclude::recall)return false;
    const uint32_t base=vm_read32(L+12),top=vm_read32(L+8);
    const unsigned argc=target==BuzzFrontendInclude::remember?4:(top==base+64?8:12);
    if(top<base || top-base!=argc*8){c->gpr[3]=0;return true;}
    auto arg=[&](unsigned index){
        std::string result;
        const uint32_t slot=base+8*index;
        if(slot>=top||vm_read32(slot+4)!=4)return result;
        const uint32_t ptr=vm_read32(slot);
        if(!ptr)return result;
        const auto size=vm_read32(ptr+12);
        if(size>64)return result;
        for(unsigned i=0;i<size;++i)result.push_back(char(vm_read8(ptr+16+i)));
        return result;
    };
    const auto key=arg(1);
    unsigned result=3; // third argument is the ordinary-round fallback
    if(target==BuzzFrontendInclude::remember){
        const auto kind=arg(2);
        std::lock_guard<std::mutex> lock(route_mutex);
        if(arg(3)=="first")active_round_pack=0;
        const unsigned slot=kind=="AllThatApply"?4:kind=="PointStealer"?5:
                            kind=="TopRank"?6:kind=="FactOrFiction"?7:kind=="HigherLower"?8:kind=="Globetrotter"?9:
                            kind=="Rollover"?10:kind=="Virus"?11:kind=="PicturePerfect"?12:0;
        if(slot && key.size()>9 && key.compare(0,4,"pack")==0 && key[8]=='/'){
            round_routes[key]=slot;
            active_round_pack=pack_number(key.c_str()+4);
        }
        else round_routes.erase(key);
        c->gpr[3]=0;
    }else{
        {
            std::lock_guard<std::mutex> lock(route_mutex);
            auto it=round_routes.find(key);if(it!=round_routes.end())result=it->second;
        }
        // Return a string already owned by THIS Lua VM.
        c->gpr[4]=result<=argc?result:3;func_0046B3A0(c);drain(c);c->gpr[3]=1;
    }
    return true;
}
// The retail resolver excludes low-priority DLC mounts from a wildcard
// search between rounds. Its own manifest gives us the selected runtime
// mount ID (not the DLC number). Only pin Studio scripts and the exact Quiz TV presentation files.
// The resolver receives a resource-relative filename, without its directory.
static bool round_media(const char* name){
    for(const char* file:{"bcl-mx_ata.sdi","bcl-mx_ps.sdi","bcl-mx_tr.sdi","bcl-mx_fof.sdi","bcl-mx_wso.sdi","bcl-mx_gt.sdi","bcl-mx_ro.sdi","bcl-mx_vi.sdi","bcl-mx_pp.sdi",
                          "bcl-bl_tr.rsf","bcl-bl_fof.rsf","bcl-bl_wso.rsf"})
        if(!strcmp(name,file))return true;
    if(!strcmp(name,"bqc-bl_ata.rsf") || !strcmp(name,"bqc-bl_ata_clock.rsf") ||
       !strcmp(name,"bqc-bl_ps.rsf"))return true;
    if(strncmp(name,"bqc-rb_",7) && strncmp(name,"bqc-mx_",7))return false;
    const char* theme=name+7;
    const char* suffix=strchr(theme,'_');
    if(!suffix || (strcmp(suffix,"_ata.sdi") && strcmp(suffix,"_ps.sdi")))return false;
    for(const char* allowed:{"default","knowledge","music","sports","lifestyle","tvcinema"})
        if(size_t(suffix-theme)==strlen(allowed) && !strncmp(theme,allowed,strlen(allowed)))return true;
    return false;
}
void buzz_frontend_resolve_round_resource(ppu_context* c, void (*resolve)(ppu_context*)){
    const uint32_t h=uint32_t(c->gpr[3]);
    if(!script_memory || vm_read32(h+0x504)!=0xffff){
        resolve(c);return;
    }
    auto lower=[](uint8_t v){return char(v>='A'&&v<='Z'?v+('a'-'A'):v);};
    char name[64]{};
    name[0]=lower(vm_read8(h+0x400));
    if(name[0]!='g' && name[0]!='b'){resolve(c);return;}
    for(unsigned i=1;i<sizeof(name)-1;++i){
        name[i]=lower(vm_read8(h+0x400+i));
        if(!name[i])break;
    }
    const bool media=round_media(name);
    if(!media && vm_read32(h+0x508)!=6){resolve(c);return;}
    constexpr char prefix[]="generated/buzzroutes";
    unsigned manifest=0;
    if(!strncmp(name,prefix,sizeof(prefix)-1) &&
       !strcmp(name+sizeof(prefix)-1+4,".clu"))
        manifest=pack_number(name+sizeof(prefix)-1);
    if(!media && !manifest && strncmp(name,"buzzmod_",8) && strcmp(name,"buzzpointstealerroundstart.clu") &&
       strcmp(name,"buzzallthatapplyroundstart.clu") &&
       strcmp(name,"buzzclassicglobetrotter.clu") && strcmp(name,"buzzclassicrollover.clu") &&
       strcmp(name,"buzzclassicvirus.clu") && strcmp(name,"buzzclassicpictureperfect.clu") &&
       strcmp(name,"buzzclassictoprank.clu") &&
       strcmp(name,"buzzclassicfactorfiction.clu") &&
       strcmp(name,"buzzclassichigherlower.clu") &&
       strcmp(name,"buzzqtvpointstealerroundstart.clu") &&
       strcmp(name,"buzzqtvpointstealerround.clu")){resolve(c);return;}
    uint32_t mount=0xffff;
    {
        std::lock_guard<std::mutex> lock(route_mutex);
        auto it=round_mounts.find(manifest?manifest:active_round_pack);
        if(it!=round_mounts.end())mount=it->second;
    }
    if(mount!=0xffff)vm_write32(h+0x504,mount);
    resolve(c);
    if(!c->gpr[3]){
        if(mount!=0xffff)vm_write32(h+0x504,0xffff);
    }else if(manifest){
        const auto found=vm_read32(c->gpr[3]+0x1c);
        if(found && found!=0xffff){
            std::lock_guard<std::mutex> lock(route_mutex);
            round_mounts[manifest]=found;
        }
    }
}
BuzzFrontendInclude buzz_frontend_target_include(uint32_t L){
    using Target = BuzzFrontendInclude;
    if(!script_memory||!L)return Target::none;
    const auto base=vm_read32(L+12),top=vm_read32(L+8);
    if(top<base+8||vm_read32(base+4)!=4)return Target::none;
    const auto string=vm_read32(base);
    if(!string)return Target::none;
    char name[128]{};
    for(unsigned i=0;i<sizeof(name)-1;++i){const auto c=char(vm_read8(string+16+i));
        if(!c)break;name[i]=(c>='A'&&c<='Z')?char(c-'A'+'a'):c;}
    const char* leaf=strrchr(name,'/');leaf=leaf?leaf+1:name;
    if(!strcmp(name,"@buzz-port/caption"))return Target::caption;
    if(!strcmp(name,"@buzz-port/globe"))return Target::globe;
    if(!strcmp(name,"@buzz-port/travel"))return Target::travel;
    if(!strcmp(name,"@buzz-port/rounds"))return Target::builtin;
    if(!strcmp(name,"@buzz-port/mod"))return Target::mod;
    if(!strcmp(name,"@buzz-port/disc"))return Target::disc;
    if(!strcmp(name,"@buzz-port/remember-round"))return Target::remember;
    if(!strcmp(name,"@buzz-port/recall-round"))return Target::recall;
    if(!strcmp(leaf,"roundpackagefunctions")||!strcmp(leaf,"roundpackagefunctions.clu")||
       !strcmp(leaf,"quizsupportcode_roundchoice")||!strcmp(leaf,"quizsupportcode_roundchoice.clu"))return Target::round_packages;
    if(!strcmp(leaf,"buzzertest")||!strcmp(leaf,"buzzertest.clu"))return Target::buzzer_test;
    if(!strcmp(leaf,"menu_callbacks")||!strcmp(leaf,"menu_callbacks.clu"))return hide_store?Target::store:Target::pack_design;
    return Target::none;
}
static std::vector<LuaChunk> mod_hooks;
static void run_chunk(ppu_context* original,uint32_t L,const LuaChunk& chunk);
void buzz_frontend_after_include(ppu_context* original,uint32_t L,BuzzFrontendInclude target){
    const auto& chunk=target==BuzzFrontendInclude::round_packages ? round_packages :
                      target==BuzzFrontendInclude::pack_design ? pack_design :
                      target==BuzzFrontendInclude::store ? store : buzzer_test;
    run_chunk(original,L,chunk);
    if(target==BuzzFrontendInclude::store || target==BuzzFrontendInclude::pack_design)
        for(const auto& hook:mod_hooks)run_chunk(original,L,hook);
}
static void run_chunk(ppu_context* original,uint32_t L,const LuaChunk& chunk){
    // Invoke guest Lua APIs on the SAME Lua thread after IncludeScript has
    // drained. Preserve the original PPU return context and restore Lua stack
    // by logical index (GC may relocate it), including on a compile/run error.
    auto call=*original;auto* previous=g_active_ctx;g_active_ctx=&call;
    call.gpr[3]=L;func_0046B388(&call);drain(&call);const auto top=call.gpr[3];
    call.gpr[3]=L;call.gpr[4]=chunk.address;call.gpr[5]=chunk.length;
    call.gpr[6]=chunk.address+chunk.length;func_0047CD10(&call);drain(&call);
    int status=int(call.gpr[3]);
    if(!status){call.gpr[3]=L;call.gpr[4]=0;call.gpr[5]=0;call.gpr[6]=0;
        func_0046C3F0(&call);drain(&call);status=int(call.gpr[3]);}
    call.gpr[3]=L;call.gpr[4]=top;func_0046B3A0(&call);drain(&call);
    g_active_ctx=previous;
    fprintf(stderr,"[frontend] %s (Lua status=%d)\n",chunk.name,status);
}
void buzz_register_frontend_policy(){
    {std::lock_guard<std::mutex> lock(route_mutex);round_routes.clear();round_mounts.clear();active_round_pack=0;}
    offline=option("BUZZ_OFFLINE");hide_store=option("BUZZ_HIDE_PSN_STORE");
    script_memory=0;
    buzz_mods::load();mod_hooks.clear();
    // The disc generator rebinds this version guard and the Lua API calls.
    if(vm_read32(0x833098)!=0x6e5980||vm_read32(0x83f008)!=0x12b760){
        fprintf(stderr,"[frontend] unsupported title bindings; policy disabled\n");offline=hide_store=false;return;
    }
    if(offline)ppu_register_function(0x12b760,no_np_account);
    script_memory=vm_stack_allocate(&g_vm_stack_alloc,65536);
    if(!script_memory||vm_commit(script_memory,65536)!=0){
        script_memory=0;
        hide_store=false;
        fprintf(stderr,"[frontend] script allocation failed\n");
    }else{
        uint32_t address=script_memory;
        for(auto* chunk : {&store, &buzzer_test, &round_packages, &pack_design, &builtin}){
            chunk->address=address;
            const auto name_size=strlen(chunk->name)+1;
            memcpy(vm_base+address,chunk->source,chunk->length);
            memcpy(vm_base+address+chunk->length,chunk->name,name_size);
            address+=chunk->length+uint32_t(name_size);
        }
        for(const auto& id:buzz_mods::order){
            std::ifstream file(buzz_mods::folder(id)/"menu.lua",std::ios::binary|std::ios::ate);
            auto size=file.tellg();
            if(size<=0 || size>256*1024)continue;
            const auto length=uint32_t(size);
            const auto bytes=length+uint32_t(id.size())+1;
            const auto ptr=vm_stack_allocate(&g_vm_stack_alloc,bytes);
            if(!ptr || vm_commit(ptr,bytes)!=0)continue;
            file.seekg(0);
            if(!file.read(reinterpret_cast<char*>(vm_base+ptr),length))continue;
            memcpy(vm_base+ptr+length,id.c_str(),id.size()+1);
            mod_hooks.push_back({nullptr,length,id.c_str(),ptr});
        }
    }
    fprintf(stderr,"[frontend] offline=%d hide-psn-store=%d; set each BUZZ_* option to 0 for original behavior\n",offline?1:0,hide_store?1:0);
}

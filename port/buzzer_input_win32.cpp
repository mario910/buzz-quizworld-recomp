#include "buzzer_input.h"
#include "framework/desktop_profile.h"
#include "buzzer_led.h"
#include "pc_settings.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <Xinput.h>
#else
#include "buzzer_sdl.h"
#include "buzzer_hid.h"
#include <SDL.h>
#ifndef __ANDROID__
#include "buzzer_hid_sdl.h"
#endif
#include <chrono>
#endif
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <mutex>

namespace {
std::mutex input_mutex;
buzz_input::Config config=buzz_input::defaults();
buzz_input::Router router;
uint64_t keyboard_held=0,previous_keyboard=0;
uint64_t touch_held=0;
#ifdef _WIN32
using GetState=DWORD(WINAPI*)(DWORD,XINPUT_STATE*);
GetState get_state=nullptr;
// DualShock 4 / DualSense pads are not XInput devices. The RawInput adapter
// (buzzer_hid_win32.cpp) publishes them by adapter index; each is bound to
// one of the four gamepad slots that XInput does not occupy.
std::array<uint16_t,4> hid_buttons{};
std::array<bool,4> hid_online{};
std::array<int,4> hid_slot{{-1,-1,-1,-1}};
bool controllers_available(){return true;} // XInput and/or RawInput Sony pads
bool xinput_state(unsigned slot,uint16_t& buttons){
    XINPUT_STATE state{};
    if(!get_state||get_state(slot,&state)!=ERROR_SUCCESS)return false;
    buttons=state.Gamepad.wButtons;
    return true;
}
uint8_t xinput_slots(){uint8_t mask=0;uint16_t ignored=0;for(unsigned s=0;s<4;++s)if(xinput_state(s,ignored))mask|=uint8_t(1u<<s);return mask;}
void place_hid_pad(unsigned index,uint8_t occupied){
    for(unsigned i=0;i<4;++i)if(i!=index&&hid_online[i]&&hid_slot[i]>=0)occupied|=uint8_t(1u<<hid_slot[i]);
    const int previous=hid_slot[index];
    hid_slot[index]=buzz_input::pick_pad_slot(occupied);
    if(hid_slot[index]==previous)return;
    if(hid_slot[index]<0)fprintf(stderr,"[input] Sony controller %u: all four gamepad slots are in use\n",index+1);
    else fprintf(stderr,"[input] Sony controller %u -> gamepad slot %d\n",index+1,hid_slot[index]);
}
bool read_pad(unsigned slot,uint16_t& buttons){
    if(xinput_state(slot,buttons)){
        // An XInput pad appeared on a slot a Sony pad was using: move that one.
        for(unsigned i=0;i<4;++i)if(hid_online[i]&&hid_slot[i]==int(slot))place_hid_pad(i,uint8_t(xinput_slots()|(1u<<slot)));
        return true;
    }
    for(unsigned i=0;i<4;++i)if(hid_online[i]&&hid_slot[i]==int(slot)){buttons=hid_buttons[i];return true;}
    return false;
}
uint64_t ticks(){return GetTickCount64();}
#else
bool controllers_ready=false;
std::array<SDL_GameController*,4> pads{};
bool receivers_ready=false;
#ifndef __ANDROID__
buzz_hid::DesktopReceivers receivers(buzz_input_physical_state);
#endif
uint64_t next_scan=0;
bool controllers_available(){return controllers_ready;}
uint64_t ticks(){
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
void scan_devices(){
    if(!controllers_ready)return;
    for(auto& pad:pads)if(pad&&!SDL_GameControllerGetAttached(pad)){
        SDL_GameControllerClose(pad);pad=nullptr;
    }
    for(int index=0;index<SDL_NumJoysticks();++index){
        const auto id=SDL_JoystickGetDeviceInstanceID(index);
        if(id<0)continue;
        if(buzz_hid::supported(SDL_JoystickGetDeviceVendor(index),SDL_JoystickGetDeviceProduct(index)))continue;
        if(SDL_IsGameController(index)){
            auto free=std::find(pads.begin(),pads.end(),nullptr);
            if(free!=pads.end()&&std::none_of(pads.begin(),pads.end(),[id](auto* pad){
                return pad&&SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad))==id;}))
                *free=SDL_GameControllerOpen(index);
        }
    }
}
bool read_pad(unsigned slot,uint16_t& buttons){
    auto* pad=pads[slot];
    if(!pad||!SDL_GameControllerGetAttached(pad))return false;
    constexpr std::pair<SDL_GameControllerButton,uint16_t> mapping[]={
        {SDL_CONTROLLER_BUTTON_DPAD_UP,1},{SDL_CONTROLLER_BUTTON_DPAD_DOWN,2},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT,4},{SDL_CONTROLLER_BUTTON_DPAD_RIGHT,8},
        {SDL_CONTROLLER_BUTTON_START,0x10},{SDL_CONTROLLER_BUTTON_BACK,0x20},
        {SDL_CONTROLLER_BUTTON_LEFTSTICK,0x40},{SDL_CONTROLLER_BUTTON_RIGHTSTICK,0x80},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER,0x100},{SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,0x200},
        {SDL_CONTROLLER_BUTTON_A,0x1000},{SDL_CONTROLLER_BUTTON_B,0x2000},
        {SDL_CONTROLLER_BUTTON_X,0x4000},{SDL_CONTROLLER_BUTTON_Y,0x8000}};
    buttons=0;
    for(const auto& [key,bit]:mapping)if(SDL_GameControllerGetButton(pad,key))buttons|=bit;
    return true;
}
#endif
uint64_t next_pad_poll=0;
std::array<uint64_t,4> next_connect{};
std::array<bool,4> connected{};
bool menu_captured=false;
bool menu_requested=false;
bool menu_enabled=false;
std::array<uint16_t,4> previous_pad_buttons{};
std::array<uint32_t,2> physical_held{};
std::array<bool,2> physical_connected{};
std::array<uint8_t,8> remote_held{};
// Automatic places: the player an AUTO pad or a keyboard key set took when it
// joined on the game's player-join screen (-1: none yet).
std::array<int,4> pad_auto_player{{-1,-1,-1,-1}};
std::array<int,8> key_player{{-1,-1,-1,-1,-1,-1,-1,-1}};
uint32_t phone_slot_mask=0;
std::array<buzz_input::JoinWatch,2> join_watch{};
bool join_was_open=false;
uint64_t join_opened_at=0;
void (*phone_release)(uint32_t,bool)=nullptr;
uint32_t joined_in_game(){return uint32_t(join_watch[0].joined())|(uint32_t(join_watch[1].joined())<<4);}
// A USB handset has a fixed player number. Reserve just the places used
// during joining, so plugging in a receiver doesn't block four phones.
uint32_t physical_claims=0;
// A short tap can reach the game between the first blink and confirmation.
// Keep it provisional so a single gameplay flash cannot reserve a place.
uint32_t pending_handsets=0;
bool blinking(uint64_t now){return join_watch[0].recent_return(now)||join_watch[1].recent_return(now);}
uint32_t claimed_slots(){
    uint32_t mask=physical_claims;
    auto add=[&](int player){if(player>=0&&unsigned(player)<config.players)mask|=1u<<player;};
    for(int player:pad_auto_player)add(player);
    for(int player:key_player)add(player);
    return mask;
}
bool join_open(uint64_t now){return join_watch[0].open(now)||join_watch[1].open(now);}
uint32_t all_players(){return (1u<<config.players)-1;}
// Players the game kept after the last player screen closed.
uint32_t in_game_mask=0;
uint32_t in_game(uint64_t now){return (join_open(now)?joined_in_game():in_game_mask)&all_players();}
uint32_t holders(){return claimed_slots()|phone_slot_mask;}
// Joined in the game but held by no device or phone (a phone that left, a lost
// session): the next device that presses takes it over, even mid-game.
uint32_t orphans(uint64_t now){
    return in_game(now)&~holders();
}
// Slots phones may not take: on the player screen, places held by local
// devices or by joined players; otherwise everything except orphaned places.
uint32_t phone_occupied(uint64_t now){
    const uint32_t free_orphans=orphans(now);
    return join_open(now)?(claimed_slots()|(in_game(now)&~free_orphans)):(all_players()&~free_orphans);
}
// Place for a device joining now: an orphaned player first, then (only on the
// player screen) the first free place; -1 if none.
int claim_place(uint64_t now){
    const uint32_t devices=holders();
    if(const uint32_t o=orphans(now))for(unsigned p=0;p<config.players;++p)if(o>>p&1)return int(p);
    if(!join_open(now))return -1;
    const uint32_t taken=devices|in_game(now);
    for(unsigned p=0;p<config.players;++p)if(!(taken>>p&1))return int(p);
    return -1;
}
// A device may claim now: on the player screen, or to take over an orphan.
bool may_claim(uint64_t now){return join_open(now)||(!join_was_open&&orphans(now));}
// The device that last drove P1 while unjoined (keyboard set N or 100+pad).
int unjoined_last=-1;uint64_t unjoined_last_at=0;
// Where an unjoined device's buttons go: P1 for menus outside the join screen,
// unless another device or phone already holds P1; nowhere while joining.
int unjoined_target(int device,bool pressed,bool open,uint64_t now){
    if(buzz_input::startup_card.visible)return 0; // a restored phone must not block a local confirmation
    if(open||(holders()&1))return -1;
    if(pressed&&blinking(now)){unjoined_last=device;unjoined_last_at=now;}
    return 0;
}
// Places that did not join in the game are released when the screen closes.
// When it opens, offer unresumed saved places for release so they do not
// leave gaps. An established phone can keep its place while offline.
uint8_t joined_logged=0;
uint32_t close_join(uint64_t now,bool& restored_only){
    restored_only=false;
    const bool open=join_open(now);
    if(open&&!join_was_open){
        physical_claims|=pending_handsets & ~holders();
        pending_handsets=0;
    }
    if(open&&uint8_t(joined_in_game())!=joined_logged){
        joined_logged=uint8_t(joined_in_game());
        fprintf(stderr,"[input] game shows joined mask=%02X\n",joined_logged);
        // A short menu-routed tap may already have joined P1. Bind its source
        // even when the second bank confirmed the screen before the first.
        if((joined_logged&1)&&!(holders()&1)&&unjoined_last>=0&&now-unjoined_last_at<10000){
            const auto device=unsigned(unjoined_last);
            if(device<config.players&&key_player[device]<0)key_player[device]=0;
            if(device>=100&&device-100<connected.size()&&connected[device-100]&&pad_auto_player[device-100]<0)
                pad_auto_player[device-100]=0;
        }
        if(joined_logged&1)unjoined_last=-1;
    }
    if(open==join_was_open)return 0;
    join_was_open=open;
    if(open){
        join_opened_at=now;
        fprintf(stderr,"[input] player-join screen open\n");
        restored_only=true;return phone_slot_mask;
    }
    const uint32_t joined=uint32_t(join_watch[0].settled(join_opened_at))|
        (uint32_t(join_watch[1].settled(join_opened_at))<<4);
    // Lit places that someone holds or the blinking confirmed are the game's
    // players; lights left on at a title screen alone do not count.
    in_game_mask=joined&(holders()|joined_in_game())&all_players();
    physical_claims&=in_game_mask;
    for(unsigned s=0;s<key_player.size();++s)if(key_player[s]>=0&&!(joined>>key_player[s]&1)){
        fprintf(stderr,"[input] keyboard set %u released P%d (not joined)\n",s+1,key_player[s]+1);key_player[s]=-1;}
    for(unsigned i=0;i<4;++i)if(pad_auto_player[i]>=0&&!(joined>>pad_auto_player[i]&1)){
        fprintf(stderr,"[input] Gamepad slot %u released P%d (not joined)\n",i,pad_auto_player[i]+1);pad_auto_player[i]=-1;}
    join_watch={};
    unjoined_last=-1;
    joined_logged=0;
    const uint32_t phones=phone_slot_mask&~joined;
    fprintf(stderr,"[input] player-join screen closed; joined mask=%02X\n",joined);
    return phones;
}
uint32_t observe_join_lights(unsigned receiver,uint8_t mask,uint64_t now,bool& restored_only){
    if(receiver>=config.players/4)return 0;
    const auto release=join_was_open&&!join_open(now) ? close_join(now,restored_only) : 0;
    // Discard taps from an isolated flash before recording the next cycle.
    if(!blinking(now)){
        pending_handsets=0;
        unjoined_last=-1;
    }
    join_watch[receiver].lights(mask,now);
    return release ? release : close_join(now,restored_only);
}
std::array<buzz_pc::MenuInputGate,buzz_input::provider_count> menu_gates{};
#ifdef _WIN32
bool foreground(){DWORD pid=0;GetWindowThreadProcessId(GetForegroundWindow(),&pid);return pid==GetCurrentProcessId();}
#else
bool focused=false; // Published by the SDL window thread under input_mutex.
#ifdef __ANDROID__
bool usb_visible=false;
#endif
bool foreground(){return focused;}
#endif
void capture_locked(bool open){
    if(menu_captured==open)return;
    menu_captured=open;
    // Key-up may be consumed by the overlay while it is open. Do not retain
    // the old event-driven down state; focused physical polling + the neutral
    // gate below will safely recover it after closing.
    keyboard_held=0;
    touch_held=0;
    for(unsigned i=0;i<menu_gates.size();++i){menu_gates[i].set_open(open);if(!open)menu_gates[i].require_neutral();router.release(i,true);}
}
void route_physical(unsigned receiver,bool active,uint64_t now) {
#ifdef __ANDROID__
    active=active&&usb_visible;
#endif
    const auto source=buzz_input::physical0+receiver;
    if(!physical_connected[receiver]){router.release(source,true);return;}
    const auto mask=uint64_t(physical_held[receiver])<<(receiver*20);
    const auto allowed=(uint64_t{1}<<(config.players*5))-1;
    if(!active){menu_gates[source].require_neutral();menu_gates[source].filter(mask);router.release(source,true);return;}
    const auto buttons=menu_gates[source].filter(mask)&allowed;
    if(buttons){
        uint32_t pressed=0;
        for(unsigned p=receiver*4;p<receiver*4+4;++p)
            if((buttons>>(p*5))&31)pressed|=1u<<p;
        const auto available=pressed & ~holders();
        if(may_claim(now))physical_claims|=available & (join_open(now)?all_players():orphans(now));
        if(!join_was_open&&blinking(now))pending_handsets|=available;
    }
    router.state(source,buttons,now);
}
// raw: key-set buttons in player bit layout (set N at bits(N,...)). Each key
// set is its own device and joins like a pad.
void route_keyboard(uint64_t raw,uint64_t now){
    const bool open=join_open(now);
    // Holding a menu key through the first blink must not become a join press.
    const auto pressed=raw & ~previous_keyboard;
    previous_keyboard=raw;
    uint64_t mapped=0;
    for(unsigned s=0;s<config.players&&s<key_player.size();++s){
        const uint8_t buttons=uint8_t((raw>>(s*5))&31);
        const bool fresh=!menu_captured&&(pressed&buzz_input::bits(s,31));
        if(key_player[s]<0&&fresh&&may_claim(now)){
            key_player[s]=claim_place(now);
            if(key_player[s]>=0){fprintf(stderr,"[input] keyboard set %u joined -> P%d\n",s+1,key_player[s]+1);}
        }
        const int target=key_player[s]>=0?key_player[s]:unjoined_target(int(s),fresh,open,now);
        if(target>=0&&buttons)mapped|=buzz_input::bits(unsigned(target),buttons);
    }
    router.state(buzz_input::keyboard,menu_gates[buzz_input::keyboard].filter(mapped),now);
}
}
void buzz_input_init(){
#ifdef __ANDROID__
    // The Activity can already be receiving USB input on another thread.
    std::unique_lock lock(input_mutex);
#endif
#ifdef _WIN32
    const auto* path=_wgetenv(L"BUZZ_INPUT_CONFIG");
#else
    const auto* path=getenv("BUZZ_INPUT_CONFIG");
#endif
    if(path){
        std::ifstream file(std::filesystem::path(path),std::ios::binary);
        if(!file){fprintf(stderr,"[input] cannot open BUZZ_INPUT_CONFIG\n");std::exit(2);}
        std::string text;char ch;
        while(text.size()<=65536&&file.get(ch))text.push_back(ch);
        std::string error;
        if(!buzz_input::parse_config(text,config,error)){fprintf(stderr,"[input] %s\n",error.c_str());std::exit(2);}
    }
    // Saved in-game preferences override the launcher's immutable snapshot.
    // Explicit legacy environment overrides below are still available to tools.
    const std::filesystem::path saved=buzz_pc::profile_directory()/"input-settings.ini";
    if(std::filesystem::exists(saved)&&!getenv("BUZZ_IGNORE_SAVED_INPUT")) {
        if(!std::filesystem::is_regular_file(saved)||std::filesystem::file_size(saved)>65536){fprintf(stderr,"[input] invalid saved input preferences\n");std::exit(2);}
        std::ifstream in(saved,std::ios::binary);std::string text{std::istreambuf_iterator<char>(in),{}},error;
        if(!in||!buzz_input::parse_config(text,config,error)){fprintf(stderr,"[input] saved preferences: %s\n",error.c_str());std::exit(2);}
        fprintf(stderr,"[input] loaded in-game controller preferences\n");
    }
    // Compatibility with existing scripts; explicit env overrides file values.
    for(unsigned p=0;p<4;++p){const std::string name=p?"BUZZ_KEYS_"+std::to_string(p+1):"BUZZ_KEYS";
        if(const char* value=getenv(name.c_str())){
            // Legacy BUZZ_KEYS uses numeric VK values, unlike human-readable file keys.
            unsigned values[5]{};char extra=0;
            int keys[5]{};
            if(sscanf(value,"%i,%i,%i,%i,%i %c",&keys[0],&keys[1],&keys[2],&keys[3],&keys[4],&extra)!=5){fprintf(stderr,"[input] invalid %s\n",name.c_str());std::exit(2);}
            for(unsigned b=0;b<5;++b){if(keys[b]<=0||keys[b]>255){fprintf(stderr,"[input] invalid %s key\n",name.c_str());std::exit(2);}values[b]=unsigned(keys[b]);}
            std::copy(values,values+5,config.keys[p].begin());
        }
    }
    if(const char* value=getenv("BUZZ_PULSE_MS")){
        char* end=nullptr;const auto pulse=strtoul(value,&end,10);
        if(end!=value&&!*end&&pulse>=10&&pulse<=5000)config.pulse_ms=unsigned(pulse);
    }
    router.set_pulse(config.pulse_ms);
#ifdef _WIN32
    {
        // Resolve the API even when mappings are disabled, so an in-game
        // settings change can enable controllers without a process restart.
        // Absolute System32 path, never search the working directory for a DLL.
        wchar_t path[MAX_PATH]{};const auto length=GetSystemDirectoryW(path,MAX_PATH);
        if(length&&length<MAX_PATH-18){
            wcscat_s(path,L"\\xinput1_4.dll");
            if(auto module=LoadLibraryW(path))get_state=reinterpret_cast<GetState>(GetProcAddress(module,"XInputGetState"));
        }
        if(!get_state)fprintf(stderr,"[input] XInput unavailable; DualShock 4/DualSense and keyboard remain active\n");
    }
#else
#ifdef __ANDROID__
    lock.unlock(); // SDL may need the Activity thread during initialization.
#endif
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    controllers_ready=SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER)==0;
    if(!controllers_ready)fprintf(stderr,"[input] SDL game controllers unavailable: %s\n",SDL_GetError());
#ifndef __ANDROID__
    const char* enabled=getenv("BUZZ_PHYSICAL_BUZZERS");
    if(!enabled || std::string(enabled)!="0"){
        const bool hid=receivers.init();
        receivers_ready=hid||controllers_ready;
        fprintf(stderr,"[buzz-hid] SDL HID=%d joystick=%d (hardware-unverified)\n",hid,controllers_ready);
        std::atexit([]{receivers.shutdown();});
    }
#endif
#endif
    fprintf(stderr,"[input] logical-players=%u receivers=%u pulse=%ums gamepads=%s background-pads=%s\n",
        config.players,config.players/4,config.pulse_ms,controllers_available()?"on":"unavailable",config.background_gamepads?"on":"off");
}
unsigned buzz_input_players(){std::lock_guard lock(input_mutex);return config.players;}
void buzz_input_capture(bool open){
    std::lock_guard lock(input_mutex);
    capture_locked(open);
}
buzz_input::Config buzz_input_current_config(){std::lock_guard lock(input_mutex);return config;}
bool buzz_input_take_menu_request(){std::lock_guard lock(input_mutex);const bool value=menu_requested;menu_requested=false;return value;}
void buzz_input_enable_menu(bool enabled){std::lock_guard lock(input_mutex);menu_enabled=enabled;if(!enabled){menu_requested=false;capture_locked(false);}}
uint16_t buzz_input_host_pad_buttons(unsigned slot){
    std::lock_guard lock(input_mutex);
    uint16_t buttons=0;
    return slot<4&&foreground()&&read_pad(slot,buttons)?buttons:0;
}
bool buzz_input_host_pad_connected(unsigned slot){
    std::lock_guard lock(input_mutex);
    uint16_t buttons=0;
    return slot<4&&read_pad(slot,buttons);
}
// From the last poll (no device reads): cheap enough for every overlay frame.
PadKind buzz_input_pad_kind(unsigned slot){
    std::lock_guard lock(input_mutex);
    if(slot>=4||!connected[slot])return PadKind::none;
#ifdef _WIN32
    for(unsigned i=0;i<4;++i)if(hid_online[i]&&hid_slot[i]==int(slot))return PadKind::playstation;
    return PadKind::xbox;
#else
    if(auto* pad=pads[slot]) {
        switch(SDL_GameControllerGetType(pad)) {
        case SDL_CONTROLLER_TYPE_PS3: case SDL_CONTROLLER_TYPE_PS4: case SDL_CONTROLLER_TYPE_PS5:
            return PadKind::playstation;
        default: break;
        }
    }
    return PadKind::xbox;
#endif
}
void buzz_input_physical_state(unsigned receiver,uint32_t buttons,bool is_connected){
    if(receiver>=2)return;
    std::lock_guard lock(input_mutex);
    physical_connected[receiver]=is_connected;physical_held[receiver]=is_connected?(buttons&0xfffff):0;
    if(!is_connected){
        physical_claims&=~(15u<<(4*receiver));
        pending_handsets&=~(15u<<(4*receiver));
        menu_gates[buzz_input::physical0+receiver].require_neutral();
    }
    route_physical(receiver,foreground(),ticks());
}
void buzz_input_hid_pad(unsigned index,uint16_t buttons,bool is_connected){
#ifdef _WIN32
    if(index>=4)return;
    std::lock_guard lock(input_mutex);
    if(!is_connected){hid_online[index]=false;hid_buttons[index]=0;hid_slot[index]=-1;return;}
    hid_buttons[index]=buttons;
    if(!hid_online[index]||hid_slot[index]<0){hid_online[index]=true;place_hid_pad(index,xinput_slots());}
#else
    (void)index;(void)buttons;(void)is_connected; // SDL GameController covers these pads
#endif
}
bool buzz_input_physical_connected(unsigned receiver){
    std::lock_guard lock(input_mutex);return receiver<2&&physical_connected[receiver];
}
uint8_t buzz_input_host_physical_buttons(){
    std::lock_guard lock(input_mutex);uint8_t result=0;
#ifdef __ANDROID__
    if(!usb_visible)return 0;
#endif
    if(!foreground())return 0;
    for(unsigned r=0;r<2;++r)if(physical_connected[r])for(unsigned p=0;p<4&&r*4+p<config.players;++p)result|=uint8_t((physical_held[r]>>(p*5))&31);
    return result;
}
bool buzz_input_reconfigure(const std::string& text,std::string& error){
    std::lock_guard lock(input_mutex);
    auto next=config;
    if(!buzz_input::parse_config(text,next,error))return false;
    if(next.players!=config.players){error="Changing the receiver count requires restarting the game";return false;}
    // Re-map held physical buttons only after they have been released; do not
    // create answers from the button used to confirm an overlay setting.
    for(unsigned i=0;i<menu_gates.size();++i){menu_gates[i].require_neutral();router.release(i,true);}
    config=next;router.set_pulse(config.pulse_ms);keyboard_held=0;
    next_pad_poll=0;next_connect.fill(0);
    return true;
}
void buzz_input_key(uint32_t key,int down){
    std::lock_guard lock(input_mutex);
    if(!key){keyboard_held=previous_keyboard=0;router.release(buzz_input::keyboard,true);return;}
    for(unsigned p=0;p<config.players;++p)for(unsigned b=0;b<5;++b)
        if(config.keys[p][b]&&config.keys[p][b]==key){const auto bit=buzz_input::bits(p,uint8_t(1u<<b));
            if(down)keyboard_held|=bit;else keyboard_held&=~bit;}
    route_keyboard(keyboard_held,ticks());
}
namespace {
uint64_t poll_locked(uint64_t scripted_pulses,uint32_t& release_phones,bool& restored_only){
    const auto now=ticks();const bool active=foreground();
    release_phones=close_join(now,restored_only);
    uint64_t polled=0;
#ifdef _WIN32
    if(active)for(unsigned p=0;p<config.players;++p)for(unsigned b=0;b<5;++b)
        if(config.keys[p][b]&&(GetAsyncKeyState(int(config.keys[p][b]))&0x8000))polled|=buzz_input::bits(p,uint8_t(1u<<b));
#endif
    if(!active){keyboard_held=0;router.release(buzz_input::keyboard,true);}
    route_keyboard(keyboard_held|polled,now);
    if(!active){touch_held=0;router.release(buzz_input::touchscreen,true);}
    router.state(buzz_input::touchscreen,menu_gates[buzz_input::touchscreen].filter(touch_held),now);
    for(unsigned receiver=0;receiver<2;++receiver)route_physical(receiver,active,now);
    // Phones intentionally work while the host window lacks focus. Menu gates
    // still suppress all gameplay and require a neutral sample on closing.
    for(unsigned p=0;p<config.players;++p){
        const auto source=buzz_input::remote0+p;
        router.state(source,menu_gates[source].filter(buzz_input::bits(p,remote_held[p])),now);
    }
    if(!menu_captured)router.pulse(buzz_input::script,scripted_pulses,now);
    if(controllers_available()&&now>=next_pad_poll){
        next_pad_poll=now+8;
        for(unsigned i=0;i<4;++i){
            if(!active&&!config.background_gamepads){router.release(buzz_input::gamepad0+i,true);continue;}
            if(!connected[i]&&now<next_connect[i])continue;
            uint16_t buttons=0;const bool found=read_pad(i,buttons);
            if(found!=connected[i]){
                fprintf(stderr,"[input] Gamepad slot %u %s (automatic player)\n",i,found?"connected":"disconnected");
                connected[i]=found;
                if(!found){
                    pad_auto_player[i]=-1;
                    previous_pad_buttons[i]=0;
                    if(unjoined_last==100+int(i))unjoined_last=-1;
                }
            }
            if(!found){next_connect[i]=now+1000;router.release(buzz_input::gamepad0+i,true);continue;}
            // Legacy custom START bindings remain gameplay bindings. Only the
            // new preset reserves START; never steal a configured buzzer key.
            const bool start_mapped=std::find(config.pad_buttons.begin(),config.pad_buttons.end(),uint16_t(0x10))!=config.pad_buttons.end();
            const auto pressed=uint16_t(buttons&~previous_pad_buttons[i]);
            if(menu_enabled&&active&&!start_mapped&&(pressed&0x10)) {
                menu_requested=true;capture_locked(true);
            }
            previous_pad_buttons[i]=buttons;
            const auto source=buzz_input::gamepad0+i;
            const auto mapped=buzz_input::map_pad(buttons,config.pad_buttons);
            // A held menu button still drives menus, but only a new press can join.
            const bool fresh=!menu_captured&&buzz_input::map_pad(pressed,config.pad_buttons);
            // A press on the game's player-join screen takes the first place
            // no device, phone or joined player holds, and joins it.
            const bool open=join_open(now);
            if(pad_auto_player[i]<0&&fresh&&may_claim(now)){
                pad_auto_player[i]=claim_place(now);
                if(pad_auto_player[i]>=0){
                    fprintf(stderr,"[input] Gamepad slot %u joined -> P%d\n",i,pad_auto_player[i]+1);
                }
            }
            const int player=pad_auto_player[i]>=0?pad_auto_player[i]:unjoined_target(100+int(i),fresh,open,now);
            const auto raw=player>=0&&unsigned(player)<config.players ? buzz_input::bits(unsigned(player),mapped):0;
            router.state(source,menu_gates[source].filter(raw),now);
        }
    }
    const auto state=menu_captured?0:router.sample(now);
    // Distinguish a stopped USB poll loop from idle or unassigned controllers.
    static const bool trace=getenv("BUZZ_TRACE_PLAYERS")!=nullptr;
    if(trace){
        static uint64_t next_log=0;
        static uint32_t previous=0;
        uint32_t active_players=0;
        for(unsigned p=0;p<config.players;++p)
            if(state&buzz_input::bits(p,31))active_players|=1u<<p;
        const auto local=claimed_slots(), game=in_game(now);
        const uint32_t snapshot=active_players|(local<<8)|(phone_slot_mask<<16)|(game<<24);
        if(snapshot!=previous||now>=next_log){
            fprintf(stderr,"[input] poll ms=%llu active=%02X local=%02X phones=%02X game=%02X joining=%d menu=%d\n",
                static_cast<unsigned long long>(now),active_players,local,phone_slot_mask,game,join_was_open,menu_captured);
            previous=snapshot;
            next_log=now+5000;
        }
    }
    return state;
}
}
uint64_t buzz_input_poll(uint64_t scripted_pulses){
    uint32_t release=0;uint64_t state=0;bool restored_only=false;void (*notify)(uint32_t,bool)=nullptr;
    {std::lock_guard lock(input_mutex);state=poll_locked(scripted_pulses,release,restored_only);notify=phone_release;}
    // Outside the input lock: releasing a phone calls back into buzz_input_remote.
    if(release&&notify)notify(release,restored_only);
    return state;
}
void buzz_input_remote(unsigned player,uint8_t held,uint8_t pressed,bool disconnected){
    std::lock_guard lock(input_mutex);
    if(player>=config.players)return;
    const auto source=buzz_input::remote0+player;
    remote_held[player]=disconnected?0:uint8_t(held&31);
    if(disconnected){router.release(source,true);menu_gates[source].require_neutral();return;}
    const auto now=ticks();
    // Include transient presses in the gate, so taps made inside the settings
    // menu (or before releasing an old hold) cannot escape as retained pulses.
    const auto allowed=menu_gates[source].filter(buzz_input::bits(player,uint8_t(held|pressed)));
    router.state(source,buzz_input::bits(player,held)&allowed,now);
    if(!menu_captured)router.pulse(source,buzz_input::bits(player,pressed)&allowed,now);
}


void buzz_input_touch(unsigned player,uint8_t held,bool cancel){
    std::lock_guard lock(input_mutex);
    constexpr auto source=buzz_input::touchscreen;
    if(cancel||player>=config.players||!foreground()){
        touch_held=0;router.release(source,true);menu_gates[source].require_neutral();return;
    }
    touch_held=buzz_input::bits(player,held);
    router.state(source,menu_gates[source].filter(touch_held),ticks());
}

#ifndef _WIN32
bool buzz_input_receivers_ready(){
    std::lock_guard lock(input_mutex);
    return receivers_ready;
}
#ifdef __ANDROID__
void buzz_input_usb_host(bool available){
    std::lock_guard lock(input_mutex);
    receivers_ready=available;
}
void buzz_input_usb_visibility(bool visible){
    std::lock_guard lock(input_mutex);
    usb_visible=visible;
    if(!visible)for(unsigned i=0;i<2;++i)route_physical(i,false,ticks());
}
#endif
// SDL events and hardware polling run on the window thread. USB report
// callbacks consume the routed state independently on guest threads.
extern "C" void buzz_input_sdl_frame(int has_focus){
    const auto now=ticks();
    const bool scan=now>=next_scan;
    if(scan)next_scan=now+1000;
    {
        std::lock_guard lock(input_mutex);
        focused=has_focus;
        if(!focused)for(unsigned i=0;i<2;++i)route_physical(i,false,now);
        if(scan)scan_devices();
    }
#ifndef __ANDROID__
    // The HID callbacks acquire input_mutex themselves. Enumeration and
    // driver I/O must not hold that mutex across guest USB polls.
    if(receivers_ready){
        if(scan)receivers.scan(controllers_ready);
        receivers.poll();
    }
#endif
}
extern "C" uint32_t buzz_sdl_key_code(int key){
    if(key>=SDLK_a&&key<=SDLK_z)return unsigned(key-SDLK_a+'A');
    if(key>=SDLK_F1&&key<=SDLK_F12)return unsigned(key-SDLK_F1+112);
    if(key>=SDLK_F13&&key<=SDLK_F24)return unsigned(key-SDLK_F13+124);
    if(key>=SDLK_0&&key<=SDLK_9)return unsigned(key);
    switch(key){
    case SDLK_BACKSPACE:return 8; case SDLK_TAB:return 9; case SDLK_RETURN:return 13;
    case SDLK_ESCAPE:return 27; case SDLK_SPACE:return 32;
    case SDLK_LEFT:return 37; case SDLK_UP:return 38; case SDLK_RIGHT:return 39; case SDLK_DOWN:return 40;
    case SDLK_INSERT:return 45; case SDLK_DELETE:return 46; case SDLK_HOME:return 36; case SDLK_END:return 35;
    case SDLK_PAGEUP:return 33; case SDLK_PAGEDOWN:return 34;
    case SDLK_LSHIFT:return 160; case SDLK_RSHIFT:return 161; case SDLK_LCTRL:return 162; case SDLK_RCTRL:return 163;
    case SDLK_LALT:return 164; case SDLK_RALT:return 165;
    case SDLK_SEMICOLON:return 186; case SDLK_EQUALS:return 187; case SDLK_COMMA:return 188;
    case SDLK_MINUS:return 189; case SDLK_PERIOD:return 190; case SDLK_SLASH:return 191;
    case SDLK_BACKQUOTE:return 192; case SDLK_LEFTBRACKET:return 219; case SDLK_BACKSLASH:return 220;
    case SDLK_RIGHTBRACKET:return 221; case SDLK_QUOTE:return 222;
    default:return 0;
    }
}
#endif

namespace {
bool reserve_phone_slot(unsigned player,bool restoring,uint64_t now){
    if(player>=config.players)return false;
    const auto bit=1u<<player;
    if(holders()&bit)return false;
    if(!restoring&&!buzz_input::startup_card.visible&&(!may_claim(now)||(phone_occupied(now)&bit)))return false;
    phone_slot_mask|=bit;
    return true;
}
}
// Called with the phone server lock held. Release callbacks run outside input_mutex.
bool buzz_input_reserve_phone_slot(unsigned player,bool restoring){
    std::lock_guard lock(input_mutex);
    return reserve_phone_slot(player,restoring,ticks());
}
void buzz_input_set_phone_slots(uint32_t mask){std::lock_guard lock(input_mutex);phone_slot_mask=mask;}
int buzz_input_pad_auto_player(unsigned slot){std::lock_guard lock(input_mutex);return slot<4?pad_auto_player[slot]:-1;}
void buzz_input_lights(unsigned receiver,uint8_t handsets){
    if(receiver>=2)return;
    uint32_t release=0;bool restored_only=false;void (*notify)(uint32_t,bool)=nullptr;
    {
        std::lock_guard lock(input_mutex);const auto now=ticks();
        const uint8_t mask=receiver<config.players/4?uint8_t(handsets&15):0;
        buzz_hid::lights[receiver].set(mask);
        static const bool trace=getenv("BUZZ_TRACE_LEDS")!=nullptr;
        static uint8_t previous[2]={255,255};
        if(trace && previous[receiver]!=mask){
            previous[receiver]=mask;
            fprintf(stderr,"[buzz-hid] LED request receiver=%u mask=%X\n",receiver+1,unsigned(mask));
        }
        release=observe_join_lights(receiver,mask,now,restored_only);
        notify=phone_release;
    }
    if(release&&notify)notify(release,restored_only);
}
// Phones may join on the player screen, or to take over an orphaned player.
bool buzz_input_join_open(){std::lock_guard lock(input_mutex);return buzz_input::startup_card.visible||may_claim(ticks());}
void buzz_input_set_phone_release(void (*release)(uint32_t,bool)){std::lock_guard lock(input_mutex);phone_release=release;}

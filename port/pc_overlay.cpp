#include "mod_catalog.h"
#include "pc_system_font.h"
#include "pc_overlay.h"
#include "framework/desktop_profile.h"
#include "pc_menu_model.h"
#include "settings_strings.h"
#include "studio_graphics.h"
#include "pc_runtime.h"
#include "pc_performance.h"
#include "pc_settings_file.h"
#include <fstream>
#include "buzzer_hid_win32.h"
#include "phone_server.h"
#include "answer_hints.h"
#include "buzzer_input.h"
#ifdef BUZZ_PC_TROPHIES
#include "trophy_progress.h"
#endif
#include "../third_party/qrcodegen/qrcodegen.hpp"
#include "ps3emu/host_overlay.h"
#include "ps3emu/host_controls.h"
#ifdef __ANDROID__
#include "android_ui.h"
extern "C" void buzz_android_menu_pause(int paused);
#endif
#include <algorithm>
#include <array>
#include <atomic>
#ifdef __APPLE__
#include <mutex>
#include <vector>
#endif
#include <chrono>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && defined(BUZZ_EXPERIMENTAL_VULKAN))
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <Xinput.h>
#include <d3d12.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx12.h>
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);
#elif !defined(__APPLE__)
#include "buzzer_sdl.h"
#include <SDL.h>
#include <imgui_impl_sdl2.h>
#endif
#include <imgui.h>
#include "narrator_control.h"
#include "pc_strings.h"
#ifndef BUZZ_QUIZTV_DESKTOP
#include "pc_mod_manager.h"
#endif
#ifdef BUZZ_REVIVAL
#include "rpcn_panel.h"
#endif
#include "round_caption.h"
#include "mod_catalog.h"
#include "round_caption_mesh.h"
#include "mod_scene_draw.h"
#ifdef BUZZ_EXPERIMENTAL_VULKAN
#include <imgui_impl_vulkan.h>
#endif
namespace buzz_caption {
inline void draw(const Frame& frame){
    static std::string last;
    static Mesh mesh;
    if(frame.title.empty())return;
    if(last!=frame.title){
        last=frame.title;
        if(!mesh.build(last)){mesh={};reject(last);return;}
    }
    if(frame.seconds<1.17f || frame.seconds>=5.96f || mesh.front.empty())return;
    // The title first slides in below the upright icon. Clear the screen
    // as the disc tips back, before the diagonal lettering flies in.
    const bool upright=frame.seconds<2.55f;
    const auto size=ImGui::GetIO().DisplaySize;
    float fit=std::min(size.x/1280,size.y/720);
    float t=std::clamp((frame.seconds-2.1f)/1.35f,0.f,1.f);
    // The retail disc leaves before the voice stream finishes.
    float leave=std::clamp((frame.seconds-5.45f)/.51f,0.f,1.f);
    float fly=(1-t)*(1-t)+leave*leave;
    float yaw=.19f+.87f*fly,roll=.31f+.3f*fly;
    float scale=std::min(810.f/mesh.width,124.f/mesh.height);
    if(upright)scale=std::min(540.f/mesh.width,67.f/mesh.height);
    float depth=mesh.height*scale*(upright?.16f:.32f);
    // Place the baseline on the lower half of the 16:9 disc shot.
    // Rotate the solid about its centre, then dolly it into the frame.
    auto project=[&](Point p,float z){
        float x=(p.x-mesh.width*.5f)*scale,y=(p.y-mesh.top-mesh.height*.5f)*scale;
        if(upright){
            float enter=std::max(0.f,(1.65f-frame.seconds)/.48f);
            float exit=std::max(0.f,(frame.seconds-2.17f)/.38f);
            return ImVec2(size.x*.5f+fit*(x+z*.2f),
                          size.y*.5f+fit*(y+z*.7f+235+185*(enter*enter+exit*exit)));
        }
        float u=x*cosf(yaw)+z*sinf(yaw),v=y+z*.63f;
        float k=fit*1500/(1500+x*sinf(yaw)+z+fly*900);
        return ImVec2(size.x*.5f+k*(u*cosf(roll)+v*sinf(roll)+fly*1700),
                      size.y*.5f+fit*38+k*(v*cosf(roll)-u*sinf(roll)-fly*560));
    };
    auto* out=ImGui::GetBackgroundDrawList();
    const auto uv=ImGui::GetFontTexUvWhitePixel();
    auto quad=[&](ImVec2 a,ImVec2 b,ImVec2 c,ImVec2 d,ImU32 col){
        out->PrimReserve(6,4);
        out->PrimQuadUV(a,b,c,d,uv,uv,uv,uv,col);
    };
    for(const auto& f:mesh.front)
        quad(project(f.a,depth),project(f.b,depth),project(f.c,depth),project(f.d,depth),IM_COL32(10,12,22,255));
    for(auto e:mesh.outline){
        auto a=project(e.a,0),b=project(e.b,0);
        auto c=project(e.b,depth),d=project(e.a,depth);
        float dx=b.x-a.x,dy=b.y-a.y;
        float light=std::abs(dy)/(std::hypot(dx,dy)+.01f);
        int l=int(27+light*50);
        quad(a,b,c,d,IM_COL32(l,l+4,l+12,255));
    }
    for(auto e:mesh.outline)
        out->AddLine(project(e.a,0),project(e.b,0),IM_COL32(35,42,63,255),fit*6);
    for(auto e:mesh.outline)
        out->AddLine(project(e.a,0),project(e.b,0),IM_COL32(154,165,184,255),fit*3);
    for(const auto& f:mesh.front){
        float v=(f.a.y-mesh.top)/mesh.height;
        int l=int(255-46*v+18*std::max(0.f,1-std::abs(v-.6f)*8));
        quad(project(f.a,0),project(f.b,0),project(f.c,0),project(f.d,0),IM_COL32(l,l,std::min(l+5,255),255));
    }
}
}

// The in-game XMB sends MENU_OPEN, DRAWING_BEGIN on opening and DRAWING_END,
// MENU_CLOSE on closing, to every registered sysutil callback. Buzz handles
// only DRAWING_BEGIN/END (it pauses); the menu pair is sent as hardware would.
extern "C" int cellSysutilBroadcastEvent(unsigned status,unsigned param);
constexpr unsigned SYSUTIL_DRAWING_BEGIN=0x0121,SYSUTIL_DRAWING_END=0x0122,
    SYSUTIL_SYSTEM_MENU_OPEN=0x0131,SYSUTIL_SYSTEM_MENU_CLOSE=0x0132;

namespace {
#ifdef BUZZ_PC_TROPHIES
constexpr int trophy_count=buzz_trophies::count;
buzz_trophies::Toast trophy_toast;
#else
constexpr int trophy_count=0;
#endif
#ifdef __ANDROID__
constexpr bool mobile_ui=true;  // touch-sized layout, Android rows
#else
constexpr bool mobile_ui=false;
#endif
#ifdef BUZZ_STUDIO_CONTROLS
buzz_pc::MenuModel menu(true,trophy_count,mobile_ui,buzz_pc::world_features && buzz_narrator::Control::available(),buzz_pc::world_features);
#else
buzz_pc::MenuModel menu(false,trophy_count,mobile_ui,buzz_pc::world_features && buzz_narrator::Control::available(),buzz_pc::world_features);
#endif
buzz_pc::Preferences preferences;
buzz_input::Config input;
buzz_phone::Status phone_status;
std::string status;
buzz_narrator::Control narrator;
uint64_t menu_ticks(){
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
#ifdef BUZZ_REVIVAL
buzz_social::Panel social;
#endif
ImGuiStyle base_style; // menu style at scale 1
float ui_scale=0;
ImGuiContext* context=nullptr;
#ifdef _WIN32
ID3D12DescriptorHeap* descriptors=nullptr;
std::array<bool,64> used{};
UINT descriptor_size=0;
HWND window=nullptr;
bool dx12_initialized=false;
#elif !defined(__APPLE__)
SDL_Window* window=nullptr;
#endif
bool initialized=false,failed=false,platform_initialized=false,vulkan_initialized=false;
// SDL delivers events on its own thread, while init() runs lazily on the render
// thread: forward events only once the SDL backend exists, not just the context.
std::atomic<bool> platform_events{false};
unsigned overlay_api=PS3_HOST_OVERLAY_D3D12;
bool pause_guest=true;
#ifdef BUZZ_EXPERIMENTAL_VULKAN
// The Vulkan frame clock can hold the guest and redraw the last frame.
constexpr bool host_pause=true;
#else
constexpr bool host_pause=false;
#endif
buzz_pc::MenuPadNavigation pad_navigation;
bool test_mode=false,pause_test=false,frame_limit_test=false,performance_test=false,tabs_test=false;
uint64_t test_delay_ms=0;
bool menu_ui_enabled=true;
buzz_pc::PerformanceSample performance_sample;
unsigned test_stage=0;
uint64_t first_frame=0;
int binding_target=0, binding_button=-1;
bool binding_pad_neutral=false;
const auto& strings(){return buzz_settings_ui::get(buzz_pc::modStrings().code);}
std::string note(const char* label){return std::string(label)+"    ";}

// Binding targets: 0 is the one layout all gamepads share, then keyboard sets 1..players.
bool binding_pad(){return binding_target==0;}
unsigned binding_keyboard(){return unsigned(binding_target-1);}

#ifdef __APPLE__
#ifdef BUZZ_REVIVAL
enum class MacEventKind { key, text, pointer, focus_lost };
#else
enum class MacEventKind { key, pointer, focus_lost };
#endif
struct MacEvent {
    MacEventKind kind;
    unsigned key = 0;
    bool down_or_repeat = false;
    float x = 0, y = 0;
    int button = -1;
};
std::mutex mac_input_mutex;
std::vector<MacEvent> mac_input;
std::atomic<bool> mac_menu_visible{false};
#endif

void capture(){
    buzz_input_capture(menu.open());
    buzz_phone::menu_open=menu.open();
#ifdef __APPLE__
    mac_menu_visible.store(menu.open(), std::memory_order_relaxed);
#endif
}
#ifdef __ANDROID__
buzz_android_ui::GpuDrivers gpu_drivers;
int gpu_revision=-1,touch_mode=buzz_android_ui::touch_auto;
void refresh_android(bool force) {
    const int revision=buzz_android_ui::revision();
    if(force||revision!=gpu_revision){gpu_revision=revision;gpu_drivers=buzz_android_ui::gpu_drivers();}
}
std::string gpu_label(const std::string& id) {
    for(const auto& driver:gpu_drivers.installed)if(driver.id==id)return driver.label;
    return id.empty()?"Android":strings().unavailable;
}
#endif
// Where a restart-only change is applied: Android has no desktop to relaunch from.
std::string restart_hint(){return buzz_pc::modStrings().restart;}
void release_resources() {
#ifdef __APPLE__
    if(platform_initialized)buzz_mac_overlay_shutdown();
#endif
#ifdef _WIN32
    if(dx12_initialized){ImGui_ImplDX12_Shutdown();dx12_initialized=false;}
#endif
#ifdef BUZZ_EXPERIMENTAL_VULKAN
    if(vulkan_initialized){ImGui_ImplVulkan_Shutdown();vulkan_initialized=false;}
#endif
    platform_events=false;
    if(platform_initialized){
#ifdef _WIN32
        ImGui_ImplWin32_Shutdown();
#elif !defined(__APPLE__)
        ImGui_ImplSDL2_Shutdown();
#endif
        platform_initialized=false;
    }
    if(context){ImGui::DestroyContext(context);context=nullptr;}
#ifdef _WIN32
    if(descriptors){descriptors->Release();descriptors=nullptr;}
    used.fill(false);
#endif
    initialized=false;
}
void pause_events(bool open) {
    if(!pause_guest)return;
    if(host_pause) {
#ifdef __ANDROID__
        buzz_android_menu_pause(open);
        return; // The combined Android pause owner publishes sysutil events.
#else
        ps3_host_set_paused(open);
#endif
    }
    const int slots=open?cellSysutilBroadcastEvent(SYSUTIL_SYSTEM_MENU_OPEN,0)+cellSysutilBroadcastEvent(SYSUTIL_DRAWING_BEGIN,0)
                        :cellSysutilBroadcastEvent(SYSUTIL_DRAWING_END,0)+cellSysutilBroadcastEvent(SYSUTIL_SYSTEM_MENU_CLOSE,0);
    fprintf(stderr,"[pc-menu] sysutil %s queued (%d callback event(s))\n",open?"SYSTEM_MENU_OPEN+DRAWING_BEGIN":"DRAWING_END+SYSTEM_MENU_CLOSE",slots);
}
void opened() {
    preferences=buzz_pc_requested_preferences();input=buzz_input_current_config();status.clear();
    fprintf(stderr,"[pc-menu] opened\n");
#ifdef __ANDROID__
    refresh_android(true);touch_mode=buzz_android_ui::touch_mode();buzz_android_ui::menu_visible(true);
#endif
    pause_events(true);
}
void navigate(buzz_pc::MenuAction action) {
    if(binding_button>=0) {
        if(action==buzz_pc::MenuAction::back||action==buzz_pc::MenuAction::toggle) {
            binding_button=-1;
            status=strings().cancel;
        }
        return;
    }
    if(menu.page()==buzz_pc::MenuPage::narrator_confirm &&
       (action==buzz_pc::MenuAction::back || action==buzz_pc::MenuAction::toggle))
        narrator.stop();
    const bool before=menu.open();menu.navigate(action);
    if(menu.open()&&!before)opened();
    if(before&&!menu.open()) {
#ifdef BUZZ_REVIVAL
        social.close();
#endif
        if(context){ImGui::GetIO().ClearInputKeys();ImGui::GetIO().ClearInputMouse();ImGui::GetIO().ClearEventsQueue();}
        fprintf(stderr,"[pc-menu] closed\n");
        pause_events(false);
#ifdef __ANDROID__
        buzz_android_ui::menu_visible(false);
#endif
    }
    capture();
}
void apply_live() {
    auto change=buzz_pc_apply_preferences(preferences,false);
    if(!change.accepted)status=change.error;
    else if(change.restart)status=restart_hint();
    else status=note(strings().applied)+buzz_pc::modStrings().save;
}
bool apply_input() {
    if(input.players!=buzz_input_players()) {status=restart_hint();return true;}
    std::string text,error;
    if(!buzz_input_format_config(input,text,error)||!buzz_input_reconfigure(text,error)){status=error;return false;}
    else status=note(strings().applied)+buzz_pc::modStrings().save;
    return true;
}
template<typename Code>
void assign_binding(std::array<Code,5>& mapping,Code code) {
    auto& selected=mapping[unsigned(binding_button)];
    const auto previous=mapping;
    if(code) {
        const auto existing=std::find(mapping.begin(),mapping.end(),code);
        if(existing!=mapping.end())*existing=selected;
        // Pad codes are button masks (LB+RB covers both bumpers): take the new
        // button away from another colour instead of letting two colours share it.
        if constexpr(std::is_same_v<Code,uint16_t>)
            for(auto& other:mapping)if(&other!=&selected&&other!=code&&(other&code))
                other=(other&~code)&&buzz_input::pad_button_name(Code(other&~code))?Code(other&~code):selected;
    }
    selected=code;
    binding_button=-1;
    if(!apply_input())mapping=previous;
}
bool save_all() {
    auto change=buzz_pc_apply_preferences(preferences,true);
    if(!change.accepted){status=change.error;return false;}
    std::string error;
    if(!buzz_pc_save_input_preferences(input,error)){status=note(buzz_pc::modStrings().failed)+error;return false;}
    if(!apply_input()){status=note(buzz_pc::modStrings().saved)+status;return false;}
    status=buzz_pc::modStrings().saved;
    if(change.restart||input.players!=buzz_input_players())status+=" "+restart_hint();
    fprintf(stderr,"[pc-menu] settings saved: volume=%u cap=%u fullscreen=%d offline=%d window=%ux%u render_scale=%u%%\n",preferences.volume_percent,preferences.fps_limit,preferences.fullscreen,preferences.offline,preferences.window_width,preferences.window_height,preferences.render_scale);
    return true;
}
void toggle_studio_effect(buzz::StudioEffect effect) {
    unsigned mask=buzz::active_studio_effects().load();
    if(effect==buzz::floor_reflections && !mobile_ui) {
        const unsigned mode=mask & (buzz::floor_reflections | buzz::simple_reflections);
        mask &= ~(buzz::floor_reflections | buzz::simple_reflections);
        if(!mode)mask |= buzz::floor_reflections | buzz::simple_reflections;
        else if(mode & buzz::simple_reflections)mask |= buzz::floor_reflections;
    } else mask ^= effect;
    preferences.studio_profile=buzz::StudioProfile::automatic;
    preferences.studio_effects=mask;
    apply_live();
}
#ifndef BUZZ_QUIZTV_DESKTOP
void mod_action(int row);
#endif
#ifdef BUZZ_REVIVAL
void toggle_social(){
    if(!buzz_social::available || binding_button>=0)return;
    if(social.visible){social.close();navigate(buzz_pc::MenuAction::toggle);return;}
    if(!menu.open())navigate(buzz_pc::MenuAction::toggle);
    social.open();
}
#endif
void act(buzz_pc::MenuAction action) {
    using buzz_pc::MenuAction;using buzz_pc::MenuPage;
#ifdef BUZZ_REVIVAL
    if(social.visible){
        if(action==MenuAction::back||action==MenuAction::toggle){social.close();return;}
        if(context){
            auto key=action==MenuAction::up?ImGuiKey_UpArrow:action==MenuAction::down?ImGuiKey_DownArrow:
                action==MenuAction::left?ImGuiKey_LeftArrow:action==MenuAction::right?ImGuiKey_RightArrow:ImGuiKey_Enter;
            auto& io=ImGui::GetIO();io.AddKeyEvent(key,true);io.AddKeyEvent(key,false);
        }
        return;
    }
    if(action==MenuAction::up && menu.tabs_focused() && buzz_social::available){toggle_social();return;}
#endif
    if(action==MenuAction::toggle||action==MenuAction::back||action==MenuAction::up||action==MenuAction::down){navigate(action);return;}
    if(!menu.open()||binding_button>=0)return;
    if(menu.tabs_focused()){navigate(action);return;}
    const int row=menu.selection(),direction=action==MenuAction::left?-1:1;
    const bool accept=action==MenuAction::accept;
    const int setting=menu.setting_row(row);
    if(menu.root()&&setting>=buzz_pc::row_save){
        if(!accept)return;
        if(setting==buzz_pc::row_save)save_all();
        else if(setting==buzz_pc::row_return)navigate(MenuAction::toggle);
        else if(setting==buzz_pc::row_quit)menu.show(MenuPage::quit_confirm);
        return;
    }
    if(menu.page()==MenuPage::narrator_confirm){
        if(!accept)return;
        if(row==1)narrator.confirm();else narrator.stop();
        menu.back();menu.select_setting(buzz_pc::row_narrator);
        return;
    }
#ifndef BUZZ_QUIZTV_DESKTOP
    if(menu.page()==MenuPage::mods){if(accept)mod_action(row);return;}
#endif
    if(menu.page()==MenuPage::trophies)return;
    if(menu.page()==MenuPage::quit_confirm) {
        if(!accept)return;
        if(row==0){menu.back();return;}
        if(row==1) {
            // Save first: what needs a restart is only kept in the file.
            if(!save_all())return;
            fprintf(stderr,"[pc-menu] restart requested\n");
#ifdef __ANDROID__
            buzz_android_ui::restart_game();return;
#else
#ifdef BUZZ_REVIVAL
            // A new game needs new private pipes. Let the original parent
            // reopen it after this process has released the runtime lock.
            std::string restart="BQS/restart";
            if(!(buzz_social::available ? buzz_social::submit(restart) : buzz_pc_spawn_restart())){status=note(buzz_pc::modStrings().saved)+strings().restart+" (!)";return;}
#else
            // The new copy waits for this one to exit before it starts.
            if(!buzz_pc_spawn_restart()){status=note(buzz_pc::modStrings().saved)+strings().restart+" (!)";return;}
#endif
#endif
        }
#ifdef _WIN32
        PostMessageW(window,WM_CLOSE,0,0);
#elif defined(__APPLE__)
        buzz_mac_overlay_request_quit();
#elif !defined(__ANDROID__)
        {SDL_Event quit{};quit.type=SDL_QUIT;SDL_PushEvent(&quit);}
#endif
        return;
    }
    if(menu.page()==MenuPage::phones) {
        if(row==0){preferences.phone_buzzers=!preferences.phone_buzzers;apply_live();}
        else if(row==1&&!accept){preferences.phone_port=unsigned(std::clamp(int(preferences.phone_port)+direction,1024,65535));apply_live();}
        else if(row==2&&accept)buzz_phone::host().set_locked(!phone_status.locked);
        else if(row==3&&accept){buzz_phone::host().reset();status=buzz_pc::modStrings().removed;}
        else if(row==4&&accept)menu.show(MenuPage::phone_seats);
        else if(row==5){preferences.phone_startup_qr=!preferences.phone_startup_qr;apply_live();}
        return;
    }
    if(menu.page()==MenuPage::phone_seats) {
        if(row<8&&accept)buzz_phone::host().kick(unsigned(row));
        else if(row==8&&accept)menu.back();
        return;
    }
    if(menu.page()==MenuPage::controller_options) {
        if(row==0&&accept){input.pad_buttons=buzz_input::defaults().pad_buttons;apply_input();}
        else if(row==1&&!accept){input.pulse_ms=unsigned(std::clamp(int(input.pulse_ms)+direction*10,10,5000));apply_input();}
        else if(row==2){input.background_gamepads=!input.background_gamepads;apply_input();}
        else if(row==3&&accept)menu.back();
        return;
    }
    if(menu.page()==MenuPage::bindings) {
        if(row==0) {
            const int count=int(input.players)+1;
            binding_target=(binding_target+direction+count)%count;
        } else if(row<=5&&accept) {
            binding_button=row-1;
            binding_pad_neutral=false;
            status=note(strings().input)+(binding_pad()?"":"Backspace / ")+"Esc - "+strings().cancel;
        } else if(row==6&&accept) {
            save_all();
        } else if(row==7&&accept) {
            menu.back();
        }
        return;
    }
    if(menu.page()==MenuPage::settings) {
        using namespace buzz_pc;
        if(setting==row_volume&&!accept){preferences.volume_percent=unsigned(std::clamp(int(preferences.volume_percent)+direction*5,0,100));apply_live();}
        else if(setting==row_narrator){
            status.clear();
            using N=buzz_narrator::Control;
            if(narrator.phase==N::consent)menu.show(MenuPage::narrator_confirm);
            else if(narrator.phase==N::error||narrator.phase==N::off){
                if(accept||direction>0)narrator.start();
            }else if(narrator.phase!=N::stopping && (accept||direction<0))narrator.stop();
        }
        else if(setting==row_narrator_volume&&!accept){
            buzz_narrator::volume.store(std::clamp(buzz_narrator::volume.load()+direction*5,0,100));
        }
        else if(setting==row_frame_lock){preferences.fps_limit=buzz_pc::next_frame_limit(preferences.fps_limit,direction);apply_live();}
        else if(setting==row_performance_overlay){preferences.performance_overlay=!preferences.performance_overlay;apply_live();fprintf(stderr,"[pc-menu] performance overlay=%d\n",buzz_pc_performance_overlay_enabled());}
        else if(setting==row_display_mode){preferences.fullscreen=!preferences.fullscreen;apply_live();}
        else if(setting==row_window_size) {
            const auto size=next_window_size({preferences.window_width,preferences.window_height},direction,preferences.aspect_ratio);
            preferences.window_width=size.width;preferences.window_height=size.height;apply_live();
            if(preferences.fullscreen&&status.rfind(strings().applied,0)==0)status=note(strings().size)+strings().window;
        }
        else if(setting==row_aspect_ratio) {
            preferences.aspect_ratio=next_aspect_ratio(preferences.aspect_ratio,direction);
            const auto size=window_size_for_aspect({preferences.window_width,preferences.window_height},preferences.aspect_ratio);
            preferences.window_width=size.width;preferences.window_height=size.height;apply_live();
        }
        else if(setting==row_render_scale){preferences.render_scale=next_render_scale(preferences.render_scale,direction);apply_live();}
        else if(setting==row_upscaler) {
            preferences.upscaler=preferences.upscaler==Upscaler::fsr1?Upscaler::bilinear:Upscaler::fsr1;apply_live();
            if(preferences.upscaler==Upscaler::fsr1&&status.rfind("Applied",0)==0)
                status=note(strings().sharp)+"FSR 1   ("+strings().size+" > "+strings().resolution+")";
        }
        else if(setting==row_sharpness&&!accept){preferences.fsr_sharpness=unsigned(std::clamp(int(preferences.fsr_sharpness)+direction*10,0,100));apply_live();}
        else if(setting==row_studio_profile) {
            const int pos=int(preferences.studio_profile);
            preferences.studio_profile=preferences.studio_effects ? buzz::StudioProfile::automatic :
                buzz::StudioProfile((pos+(direction<0?3:1))%4);
            preferences.studio_effects.reset();
            apply_live();
        }
        else if(setting==row_studio_reflections)toggle_studio_effect(buzz::floor_reflections);
        else if(setting==row_studio_bloom)toggle_studio_effect(buzz::bloom);
        else if(setting==row_studio_audience)toggle_studio_effect(buzz::audience_lighting);
        else if(setting==row_texture_replace){preferences.texture_replace=!preferences.texture_replace;apply_live();}
        else if(setting==row_texture_dump){preferences.texture_dump=!preferences.texture_dump;apply_live();}
        else if(setting==row_texture_auto){preferences.texture_auto_upscale=!preferences.texture_auto_upscale;apply_live();}
#ifdef BUZZ_REVIVAL
        else if(setting==row_offline){
            if(buzz_social::available){if(accept)toggle_social();}
            else{preferences.offline=!preferences.offline;apply_live();}
        }
#else
        else if(setting==row_offline){preferences.offline=!preferences.offline;apply_live();}
#endif
#ifdef __ANDROID__
        else if(setting==row_gpu_driver) {
            refresh_android(true);
            const auto& list=gpu_drivers.installed;
            int index=0;
            for(int i=0;i<int(list.size());++i)if(list[size_t(i)].id==gpu_drivers.selected)index=i;
            index=(index+direction+int(list.size()))%int(list.size());
            buzz_android_ui::select_gpu_driver(list[size_t(index)].id);refresh_android(true);
            status=gpu_drivers.selected==gpu_drivers.active?buzz_pc::modStrings().active:restart_hint();
        }
        else if(setting==row_gpu_install&&accept) {
            buzz_android_ui::install_gpu_driver();
            status=note(buzz_pc::modStrings().install)+"ZIP (AdrenoTools / Mesa Turnip)";
        }
        else if(setting==row_gpu_remove&&accept) {
            refresh_android(true);
            const auto id=gpu_drivers.selected,label=gpu_label(id);
            if(id.empty())status=note(strings().remove)+"Android - "+strings().unavailable;
            else if(id==gpu_drivers.active)status=note(buzz_pc::modStrings().active)+restart_hint();
            else if(buzz_android_ui::remove_gpu_driver(id)){refresh_android(true);status=note(buzz_pc::modStrings().removed)+label+" / Android";}
            else status=note(strings().remove)+label+" (!)";
        }
#endif
    }else {
        // Game controllers are always on; there is no switch to turn them off.
        // Pads join players automatically on the game's player screen.
        if(row==0&&accept){binding_target=0;menu.show(MenuPage::bindings);}
        else if(row==1){input.players=input.players==4?8:4;status=restart_hint();}
        else if(row==2&&menu.world_features()){preferences.button_hints=!preferences.button_hints;apply_live();}
        else if(row==(menu.world_features()?3:2)&&accept)menu.show(MenuPage::controller_options);
#ifdef __ANDROID__
        else if(row==4) {
            touch_mode=(touch_mode+direction+3)%3;buzz_android_ui::set_touch_mode(touch_mode);
            status=note(strings().touch)+(touch_mode==buzz_android_ui::touch_auto?strings().hidden:touch_mode==buzz_android_ui::touch_always?strings().always:buzz_pc::modStrings().off);
        }
#endif
    }
}
// Key values are the portable saved binding codes (Win32 VK numbers).
void key_down(unsigned key,bool repeated){
    using buzz_pc::MenuAction;
#ifdef BUZZ_REVIVAL
    if(key==119 && buzz_social::available){if(!repeated)toggle_social();return;}
    if(social.visible){
        if(key==27 && !repeated)social.close();
        return;
    }
#endif
    if(key==27){if(!repeated)navigate(MenuAction::toggle);return;}
    if(binding_button>=0){
        if(!repeated&&!binding_pad()&&key>0&&key<=255)
            assign_binding(input.keys[binding_keyboard()],key==8?0u:key);
        return;
    }
    if(menu.open()) {
        if(const unsigned button=buzz_pc::buzzer_menu_key(input,key)){
            if(!repeated||button!=1)act(buzz_pc::buzzer_menu_action(button));
            return;
        }
    }
    if(key==38)act(MenuAction::up);else if(key==40)act(MenuAction::down);
    else if(key==37)act(MenuAction::left);else if(key==39)act(MenuAction::right);
    else if(!repeated&&(key==13||key==32))act(MenuAction::accept);
    else if(!repeated&&key==8)act(MenuAction::back);
}
#ifdef __APPLE__
void process_mac_events(const ps3_host_overlay_frame& frame) {
    std::vector<MacEvent> events;
    {
        std::lock_guard lock(mac_input_mutex);
        events.swap(mac_input);
    }
    for (const auto& event : events) {
        if (event.kind == MacEventKind::key) {
            key_down(event.key,event.down_or_repeat);
#ifdef BUZZ_REVIVAL
            if(context && social.visible){
                auto k=event.key==8?ImGuiKey_Backspace:event.key==9?ImGuiKey_Tab:event.key==13?ImGuiKey_Enter:
                    event.key==37?ImGuiKey_LeftArrow:event.key==38?ImGuiKey_UpArrow:event.key==39?ImGuiKey_RightArrow:
                    event.key==40?ImGuiKey_DownArrow:ImGuiKey_None;
                if(k!=ImGuiKey_None){auto& io=ImGui::GetIO();io.AddKeyEvent(k,true);io.AddKeyEvent(k,false);}
            }
        } else if (event.kind==MacEventKind::text){
            if(context && social.visible)ImGui::GetIO().AddInputCharacterUTF16(ImWchar16(event.key));
#endif
        } else if (context && event.kind == MacEventKind::focus_lost) {
            ImGui::GetIO().AddFocusEvent(false);
        } else if (context && menu.open()) {
            auto& io = ImGui::GetIO();
            io.AddFocusEvent(true);
            io.AddMousePosEvent(event.x * frame.width,event.y * frame.height);
            if (event.button >= 0) io.AddMouseButtonEvent(event.button,event.down_or_repeat);
        }
    }
}
#else
int message(void* handle,unsigned msg,uintptr_t wp,intptr_t lp) {
#ifdef _WIN32
    buzz_hid_host_message(handle,msg,wp,lp);
    if(!menu_ui_enabled||failed)return 0;
#ifdef BUZZ_REVIVAL
    if(msg==WM_KEYDOWN&&(wp==VK_ESCAPE || (wp==VK_F8 && buzz_social::available))){key_down(unsigned(wp),lp&(1ll<<30));return 1;}
#else
    if(msg==WM_KEYDOWN&&wp==VK_ESCAPE){key_down(unsigned(wp),lp&(1ll<<30));return 1;}
#endif
    if(!menu.open())return 0;
    if(msg==WM_KILLFOCUS){pad_navigation.reset();if(context)ImGui::GetIO().ClearInputKeys();}
    if(context)ImGui_ImplWin32_WndProcHandler(static_cast<HWND>(handle),msg,WPARAM(wp),LPARAM(lp));
    if(msg==WM_KEYDOWN||(msg==WM_SYSKEYDOWN&&binding_button>=0))key_down(unsigned(wp),lp&(1ll<<30));
    return msg==WM_KEYDOWN||msg==WM_KEYUP||msg==WM_CHAR||msg==WM_LBUTTONDOWN||msg==WM_LBUTTONUP||msg==WM_RBUTTONDOWN||msg==WM_RBUTTONUP||msg==WM_MOUSEWHEEL||msg==WM_MOUSEMOVE;
#else
    (void)handle;(void)msg;(void)wp;
    const auto& event=*reinterpret_cast<const SDL_Event*>(lp);
    if(!menu_ui_enabled||failed)return 0;
#ifdef BUZZ_REVIVAL
    if(event.type==SDL_KEYDOWN&&(event.key.keysym.sym==SDLK_ESCAPE || (event.key.keysym.sym==SDLK_F8 && buzz_social::available))){key_down(event.key.keysym.sym==SDLK_F8?119:27,event.key.repeat);return 1;}
#else
    if(event.type==SDL_KEYDOWN&&event.key.keysym.sym==SDLK_ESCAPE){key_down(27,event.key.repeat);return 1;}
#endif
    if(!menu.open())return 0;
    if(platform_events)ImGui_ImplSDL2_ProcessEvent(&event);
#ifdef BUZZ_REVIVAL
    if(social.visible && event.type==SDL_TEXTINPUT)return 1;
#endif
    if(event.type==SDL_KEYDOWN)key_down(buzz_sdl_key_code(event.key.keysym.sym),event.key.repeat);
    return event.type==SDL_KEYDOWN||event.type==SDL_KEYUP;
#endif
}
#endif
#ifdef _WIN32
void alloc_descriptor(ImGui_ImplDX12_InitInfo*,D3D12_CPU_DESCRIPTOR_HANDLE* cpu,D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
    for(unsigned i=0;i<used.size();++i)if(!used[i]) {
        used[i]=true;*cpu=descriptors->GetCPUDescriptorHandleForHeapStart();cpu->ptr+=SIZE_T(i)*descriptor_size;
        *gpu=descriptors->GetGPUDescriptorHandleForHeapStart();gpu->ptr+=UINT64(i)*descriptor_size;return;
    }
    IM_ASSERT(false&&"PC menu descriptor pool exhausted");cpu->ptr=0;gpu->ptr=0;
}
void free_descriptor(ImGui_ImplDX12_InitInfo*,D3D12_CPU_DESCRIPTOR_HANDLE cpu,D3D12_GPU_DESCRIPTOR_HANDLE) {
    const auto first=descriptors->GetCPUDescriptorHandleForHeapStart();const auto slot=(cpu.ptr-first.ptr)/descriptor_size;
    if(slot<used.size())used[slot]=false;
}
#endif
#ifdef BUZZ_EXPERIMENTAL_VULKAN
PFN_vkVoidFunction vulkan_function(const char* name,void* user) {
    auto vulkan=static_cast<const ps3_host_overlay_vulkan*>(user);
    return reinterpret_cast<PFN_vkVoidFunction>(vulkan->get_instance_proc_addr(vulkan->instance,name));
}
bool init_vulkan(const ps3_host_overlay_frame& frame) {
    const auto& vulkan=*frame.vulkan;
    if(!ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_0,vulkan_function,const_cast<ps3_host_overlay_vulkan*>(&vulkan)))return false;
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion=VK_API_VERSION_1_0;info.Instance=static_cast<VkInstance>(vulkan.instance);
    info.PhysicalDevice=static_cast<VkPhysicalDevice>(vulkan.physical_device);info.Device=static_cast<VkDevice>(frame.device);
    info.QueueFamily=vulkan.queue_family;info.Queue=static_cast<VkQueue>(frame.queue);
    info.DescriptorPoolSize=IMGUI_IMPL_VULKAN_MINIMUM_IMAGE_SAMPLER_POOL_SIZE;
    info.MinImageCount=std::max(2u,vulkan.min_image_count);info.ImageCount=std::max(info.MinImageCount,vulkan.image_count);
    info.PipelineInfoMain.RenderPass=static_cast<VkRenderPass>(vulkan.render_pass);info.PipelineInfoMain.Subpass=0;
    info.PipelineInfoMain.MSAASamples=VK_SAMPLE_COUNT_1_BIT;
    if(!ImGui_ImplVulkan_Init(&info))return false;
    vulkan_initialized=true;
    return true;
}
#endif
bool init(const ps3_host_overlay_frame& frame) {
    overlay_api=frame.api;
#if defined(__APPLE__)
    if(frame.api!=PS3_HOST_OVERLAY_METAL)return false;
#else
    window=static_cast<decltype(window)>(frame.window);
#ifdef _WIN32
    if(frame.api==PS3_HOST_OVERLAY_D3D12) {
        auto device=static_cast<ID3D12Device*>(frame.device);
        D3D12_DESCRIPTOR_HEAP_DESC desc{};desc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;desc.NumDescriptors=UINT(used.size());desc.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if(FAILED(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&descriptors))))return false;
        descriptor_size=device->GetDescriptorHandleIncrementSize(desc.Type);
    }
#endif
#ifndef BUZZ_EXPERIMENTAL_VULKAN
    else return false;
#else
#ifdef _WIN32
    else
#endif
    if(frame.api!=PS3_HOST_OVERLAY_VULKAN||!frame.vulkan)return false;
#endif
#endif
    IMGUI_CHECKVERSION();context=ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;
    io.ConfigFlags|=ImGuiConfigFlags_NoMouseCursorChange; // never change the RDP user's cursor
    ImGui::StyleColorsDark();auto& style=ImGui::GetStyle();style.FrameRounding=9;style.WindowRounding=14;
    style.FramePadding=ImVec2(16,9);style.ItemSpacing=ImVec2(12,9);style.WindowPadding=ImVec2(26,22);style.FontSizeBase=22;
    base_style=style;ui_scale=0;
    if(const char* font=buzz_system_ui_font())io.Fonts->AddFontFromFileTTF(font,22);
    if(const char* extra=buzz_script_font(buzz_pc::modStrings().code)){
        ImFontConfig cfg;
        cfg.MergeMode=!io.Fonts->Fonts.empty();
        io.Fonts->AddFontFromFileTTF(extra,22,&cfg);
    }
#ifdef _WIN32
    if(!ImGui_ImplWin32_Init(window))return false;
#elif defined(__APPLE__)
    if(!buzz_mac_overlay_init(frame))return false;
#else
    if(!ImGui_ImplSDL2_InitForVulkan(window))return false;
#endif
    platform_initialized=true;
#ifndef _WIN32
    platform_events=true;
#endif
#ifdef BUZZ_EXPERIMENTAL_VULKAN
    if(frame.api==PS3_HOST_OVERLAY_VULKAN) {
        if(!init_vulkan(frame))return false;
        initialized=true;fprintf(stderr,"[pc-menu] Vulkan overlay initialized\n");return true;
    }
#endif
#ifdef _WIN32
    ImGui_ImplDX12_InitInfo info{};info.Device=static_cast<ID3D12Device*>(frame.device);info.CommandQueue=static_cast<ID3D12CommandQueue*>(frame.queue);
    info.NumFramesInFlight=int(frame.frames_in_flight);info.RTVFormat=DXGI_FORMAT(frame.format);info.DSVFormat=DXGI_FORMAT_UNKNOWN;
    info.SrvDescriptorHeap=descriptors;info.SrvDescriptorAllocFn=alloc_descriptor;info.SrvDescriptorFreeFn=free_descriptor;
    if(!ImGui_ImplDX12_Init(&info))return false;
    dx12_initialized=true;
    initialized=true;fprintf(stderr,"[pc-menu] D3D12 overlay initialized\n");return true;
#elif defined(__APPLE__)
    initialized=true;fprintf(stderr,"[pc-menu] Metal overlay initialized\n");return true;
#else
    return false;
#endif
}
void phone_control(buzz_phone::MenuCommand cmd){
    using C=buzz_phone::MenuCommand;
    using namespace buzz_pc;
    if(cmd==C::none)return;
    if(cmd==C::open){if(!menu.open())navigate(MenuAction::toggle);return;}
    if(!menu.open())return;
    if(cmd==C::resume){
        if(binding_button>=0)navigate(MenuAction::back);
        navigate(MenuAction::toggle);return;
    }
    if(cmd==C::back){act(MenuAction::back);return;}
#ifdef BUZZ_REVIVAL
    // A LAN player can navigate settings, but cannot operate the account
    // panel, launch external tools, or confirm exit/restart on the PC.
    if(social.visible || binding_button>=0)return;
    if(cmd==C::up && menu.tabs_focused())return;
#else
    // A LAN player cannot launch external tools or confirm exit/restart.
    if(binding_button>=0)return;
#endif
    if(cmd==C::accept && !menu.tabs_focused()){
        if(menu.page()==MenuPage::quit_confirm && menu.selection()!=0)return;
        if(menu.page()==MenuPage::mods && menu.selection()<menu.option_rows())return;
#ifdef BUZZ_REVIVAL
        if(menu.page()==MenuPage::settings && menu.setting_row(menu.selection())==row_offline && buzz_social::available)return;
#endif
    }
    switch(cmd){
        case C::up:act(MenuAction::up);break;
        case C::down:act(MenuAction::down);break;
        case C::left:act(MenuAction::left);break;
        case C::right:act(MenuAction::right);break;
        case C::accept:act(MenuAction::accept);break;
        default:break;
    }
}
void controller() {
    using buzz_pc::MenuAction;
    if(buzz_input_take_menu_request())navigate(MenuAction::toggle);
    if(!menu.open()){pad_navigation.reset();return;}
    if(binding_button>=0&&binding_pad()) {
        uint16_t buttons=0;for(unsigned i=0;i<4;++i)buttons|=buzz_input_host_pad_buttons(i); // any pad
        if(!buttons)binding_pad_neutral=true;
        if(binding_pad_neutral&&buttons&&buttons!=0x10&&buzz_input::pad_button_name(buttons))
            assign_binding(input.pad_buttons,buttons);
        // Track raw buttons while capturing so the newly assigned press never
        // navigates the menu when capture ends.
        pad_navigation.sample(buttons,menu_ticks());
        return;
    }
    uint16_t buttons=0;for(unsigned i=0;i<4;++i)buttons|=buzz_input_host_pad_buttons(i);
    const auto physical=buzz_input_host_physical_buttons();
    // Same five colours on every page. At the tab strip yellow/green change
    // tab, red enters; up from the first option returns to the strip.
    // Escape/START opens the menu; no gameplay button chord is reserved.
    if(physical&1)buttons|=0x200;
    if(physical&16)buttons|=1;if(physical&8)buttons|=2;
    if(physical&2)buttons|=4;if(physical&4)buttons|=8;
    const auto pressed=pad_navigation.sample(buttons,menu_ticks());
    if(pressed&1)act(MenuAction::up);if(pressed&2)act(MenuAction::down);if(pressed&4)act(MenuAction::left);if(pressed&8)act(MenuAction::right);
    if(pressed&(0x1000|0x100|0x200))act(MenuAction::accept); // A/Cross, LB/L1 (red) or RB/R1
    if(pressed&0x2000)act(MenuAction::back);
}
std::string row_label(int row) {
    using buzz_pc::MenuPage;
    const auto& tr=buzz_pc::modStrings();
    const auto& t=strings();
    const auto flag=[&](bool enabled){return std::string_view(tr.code)=="pl"?(enabled?"Wł.":"Wył."):(enabled?tr.on:tr.off);};
    const auto profile=[&](buzz::StudioProfile v){
        using P=buzz::StudioProfile;
        return v==P::quality?t.quality:v==P::balanced?t.balanced:v==P::performance?t.speed:"Auto";
    };
    const char* binding_colors[]={t.red,t.yellow,t.green,t.orange,t.blue};
    const int setting=menu.setting_row(row);
    if(menu.root()&&setting>=buzz_pc::row_save)
        return setting==buzz_pc::row_save?tr.save:setting==buzz_pc::row_return?tr.resume:tr.quit;
    if(menu.page()==MenuPage::narrator_confirm)return row==0?t.cancel:t.download;
    if(menu.page()==MenuPage::quit_confirm){
        return row==0?tr.resume:row==1?t.restart:t.exit;
    }
    if(menu.page()==MenuPage::phones) {
        if(row==0)return note(tr.phones)+(phone_status.running?flag(true):preferences.phone_buzzers?t.unavailable:flag(false));
        if(row==1)return "HTTP   /   "+std::to_string(preferences.phone_port);
        if(row==2)return note(t.join)+(phone_status.locked?t.locked:t.open);
        if(row==3)return note(t.remove)+tr.phones+"  (P1–8)";
        if(row==5)return note(t.startupQR)+flag(preferences.phone_startup_qr);
        return std::string(tr.phones)+"   >";
    }
    if(menu.page()==MenuPage::phone_seats) {
        if(row==8)return t.back;
        const auto player=unsigned(row);const auto& seat=phone_status.seats[player];
        if(player>=buzz_input_players())return "P"+std::to_string(player+1)+": "+t.unavailable+" (P1–4)";
        return "P"+std::to_string(player+1)+": "+(seat.reserved?seat.name+" ["+(seat.online?tr.active:tr.inactive)+"] - "+t.remove:"–");
    }
    if(menu.page()==MenuPage::controller_options) {
        if(row==0)return note(t.preset)+"(L1/R1 + A/B/X/Y)";
        if(row==1)return note(t.hold)+std::to_string(input.pulse_ms)+" ms";
        if(row==2)return note(t.background)+flag(input.background_gamepads);
        return t.back;
    }
    if(menu.page()==MenuPage::bindings) {
        if(row==0)return binding_pad()?std::string(t.pad):note(t.keyboard)+"P"+std::to_string(binding_target);
        if(row==6)return tr.save;
        if(row==7)return t.back;
        const auto color=unsigned(row-1);
        std::string value;
        if(binding_pad())value=buzz_input::pad_button_name(input.pad_buttons[color]);
        else {
            const auto key=input.keys[binding_keyboard()][color];
            if(!key)value="–";
            else if(key==32)value="SPACE";
            else if((key>='A'&&key<='Z')||(key>='0'&&key<='9'))value=char(key);
            else value="#"+std::to_string(key);
        }
        return std::string(binding_colors[color])+": "+(binding_button==int(color)?t.input:value);
    }
    if(menu.page()==MenuPage::settings) {
        using namespace buzz_pc;
        const auto size=[](unsigned w,unsigned h){return std::to_string(w)+"x"+std::to_string(h);};
        switch(setting) {
            case row_narrator:{
                using C=buzz_narrator::Control;
                switch(narrator.phase){
                    case C::on:return note(t.reader)+tr.on+"  "+narrator.detail;
                    case C::error:return note(t.reader)+tr.off+"  ["+t.retry+"]";
                    case C::checking:return note(t.reader)+tr.language+"…";
                    case C::consent:return note(t.reader)+tr.download;
                    case C::loading:return note(t.reader)+tr.downloading+"…";
                    case C::stopping:return note(t.reader)+t.cancel+"…";
                    default:return note(t.reader)+tr.off;
                }
            }
            case row_narrator_volume:return note(t.readerVolume)+std::to_string(buzz_narrator::volume.load())+"%";
            case row_volume:return note(t.volume)+std::to_string(preferences.volume_percent)+"%";
            case row_frame_lock:return note(t.limit)+(preferences.fps_limit?std::to_string(preferences.fps_limit)+" FPS":std::string(t.unlimited));
            case row_performance_overlay:return note(t.hud)+flag(preferences.performance_overlay);
            case row_display_mode:return note(t.mode)+(preferences.fullscreen?t.borderless:t.window);
            case row_window_size: {
                std::string value=!preferences.window_width?"1280x720":size(preferences.window_width,preferences.window_height);
                bool preset=!preferences.window_width;
                for(auto p:window_presets)preset|=p.width==preferences.window_width&&p.height==preferences.window_height;
                if(!preset)value+=std::string(" ")+t.custom;
                return note(t.size)+value+(preferences.fullscreen?std::string(" [")+t.window+"]":"");
            }
            case row_aspect_ratio:
                return note(t.ratio)+aspect_ratio_name(preferences.aspect_ratio)+
                       (preferences.aspect_ratio==AspectRatio::wide16x9?"":" HOR+")+
                       (preferences.aspect_ratio!=buzz_pc_active_aspect_ratio()?" *":"");
            case row_render_scale: {
                const auto active=buzz_pc_active_render_scale();
                const auto scaled=[](unsigned v,unsigned pct){return (v*pct+50)/100;};
                return note(t.resolution)+size(scaled(1280,preferences.render_scale),scaled(720,preferences.render_scale))+
                       (preferences.render_scale!=active?" *":"");
            }
            case row_upscaler:return note(t.filter)+(preferences.upscaler==Upscaler::fsr1?"AMD FSR 1":t.linear);
            case row_sharpness:return note(t.sharp)+"FSR   "+std::to_string(preferences.fsr_sharpness)+"%";
            case row_studio_profile: {
                std::string label=note(t.profile);
                if(preferences.studio_effects)return label+t.custom;
                if(preferences.studio_profile==buzz::StudioProfile::automatic) {
                    if(buzz::default_studio_effects())return label+t.custom;
                    return label+"Auto ("+profile(buzz::automatic_choice.load())+")";
                }
                return label+profile(preferences.studio_profile);
            }
            case row_studio_reflections:return note(t.reflection)+
                ((buzz::active_studio_effects().load() & buzz::simple_reflections)?t.simple:flag(buzz::studio_effect_enabled(buzz::floor_reflections)));
            case row_studio_bloom:return note(t.glow)+flag(buzz::studio_effect_enabled(buzz::bloom));
            case row_studio_audience:return note(t.audience)+flag(buzz::studio_effect_enabled(buzz::audience_lighting));
            case row_texture_replace:return note(t.textures)+flag(preferences.texture_replace)+" *";
            case row_texture_dump:return note(t.dump)+flag(preferences.texture_dump)+" *";
            case row_texture_auto:return note(t.scale)+flag(preferences.texture_auto_upscale)+" *";
            case row_offline:
#ifdef BUZZ_REVIVAL
                if(buzz_social::available)return std::string("RPCN     /     ")+social.t(social.account.empty()?0:10)+"     [F8]";
#endif
                return note(t.offline)+flag(preferences.offline)+" *";
#ifdef __ANDROID__
            case row_gpu_driver:return note(t.driver)+gpu_label(gpu_drivers.selected)+(gpu_drivers.selected!=gpu_drivers.active?" *":"");
            case row_gpu_install:return note(tr.install)+t.driver+" (ZIP)…";
            case row_gpu_remove:return note(t.remove)+(gpu_drivers.selected.empty()?t.driver:gpu_label(gpu_drivers.selected));
#endif
            default:return "";
        }
    }
#ifdef __ANDROID__
    if(row==4)return note(t.touch)+(touch_mode==buzz_android_ui::touch_auto?t.hidden:
        touch_mode==buzz_android_ui::touch_always?t.always:tr.off);
#endif
    switch(row) {
        case 0:return std::string(t.bindings)+"  >";
        case 1:return note(t.slots)+std::to_string(input.players)+" *";
        case 2:if(menu.world_features())return note(t.hints)+flag(preferences.button_hints);
            [[fallthrough]];
        default:return std::string(t.advanced)+"  >";
    }
}
bool row_adjustable(int row) {
    const int setting=menu.setting_row(row);
    return (menu.page()==buzz_pc::MenuPage::settings&&(setting==buzz_pc::row_volume||setting==buzz_pc::row_narrator_volume||setting==buzz_pc::row_frame_lock||setting==buzz_pc::row_window_size||setting==buzz_pc::row_aspect_ratio||setting==buzz_pc::row_render_scale||setting==buzz_pc::row_sharpness||setting==buzz_pc::row_gpu_driver))||
        (mobile_ui&&menu.page()==buzz_pc::MenuPage::controllers&&row==4)||
        (menu.page()==buzz_pc::MenuPage::controller_options&&row==1)||
        (menu.page()==buzz_pc::MenuPage::bindings&&row==0)||
        (menu.page()==buzz_pc::MenuPage::phones&&row==1);
}
// Startup instructions share the hosted LAN address with the Phones tab.
// Draw in a 1280x720 safe area and keep each QR module on whole pixels.
void draw_phone_card(const std::string& url){
    auto* draw=ImGui::GetForegroundDrawList();
    const auto view=ImGui::GetIO().DisplaySize;
    const float s=std::min(view.x/1280.f,view.y/720.f);
    if(s<=0)return;
    const float x=(view.x-1280*s)/2,y=(view.y-720*s)/2;
    auto at=[&](float a,float b){return ImVec2(x+s*a,y+s*b);};
    auto rect=[&](float a,float b,float w,float h,float r,ImU32 c){draw->AddRectFilled(at(a,b),at(a+w,b+h),c,r*s);};
    auto dot=[&](float a,float b,float r,ImU32 c){draw->AddCircleFilled(at(a,b),r*s,c,64);};
    const auto white=IM_COL32_WHITE,ink=IM_COL32(23,23,26,255);
    const auto& t=strings();
    // Give the instruction text a narrow, heavy face without changing the
    // menu atlas or losing the fallback glyphs for non-Latin scripts.
    const std::string_view lang=buzz_pc::modStrings().code;
    const float narrow=(lang=="ja"||lang=="ko"||lang=="zh")?1.f:.79f;
    auto text=[&](float cx,float cy,float size,float width,const char* str,ImU32 color=IM_COL32_WHITE){
        auto* font=ImGui::GetFont();
        float px=size*s;
        auto dims=font->CalcTextSizeA(px,FLT_MAX,0,str);
        const float stretch=std::min(narrow,width*s/std::max(1.f,dims.x));
        const auto center=at(cx,cy);
        const auto begin=draw->VtxBuffer.Size;
        for(int i=0;i<2;++i)
            draw->AddText(font,px,{center.x-dims.x*.5f+i*std::max(1.f,px*.038f),center.y-dims.y*.5f},color,str);
        for(int i=begin;i<draw->VtxBuffer.Size;++i){
            auto& p=draw->VtxBuffer[i].pos;
            p.x=center.x+(p.x-center.x)*stretch;
        }
        return dims.x*stretch/s;
    };
    draw->AddRectFilled({0,0},view,IM_COL32_BLACK);
    text(640,57,38,1080,t.phoneTitle);
    text(640,101,29,1060,t.scan);
    // White-rimmed diagram, shaded like the original setup illustrations.
    rect(190,144,900,378,18,white);
    const int panel=draw->VtxBuffer.Size;
    rect(194,148,892,370,14,white);
    for(int i=panel;i<draw->VtxBuffer.Size;++i){
        auto& v=draw->VtxBuffer[i];
        const float k=std::clamp((v.pos.y-y-148*s)/(370*s),0.f,1.f);
        v.col=IM_COL32(int(244-148*k),int(247-113*k),int(251-44*k),v.col>>IM_COL32_A_SHIFT);
    }

    static std::string last;
    static std::unique_ptr<qrcodegen::QrCode> code;
    if(last!=url){
        try{code=std::make_unique<qrcodegen::QrCode>(qrcodegen::QrCode::encodeText(url.c_str(),qrcodegen::QrCode::Ecc::MEDIUM));last=url;}
        catch(...){buzz_input::startup_card.visible=false;return;}
    }
    const int count=code->getSize(),unit=std::max(1,int(322*s/(count+8)));
    const auto center=at(424,316);
    const float left=std::round(center.x-count*unit*.5f),up=std::round(center.y-count*unit*.5f);
    rect(253,161,342,344,12,white);
    for(int j=0;j<count;++j)for(int i=0;i<count;++i)if(code->getModule(i,j))
        draw->AddRectFilled({left+i*unit,up+j*unit},{left+(i+1)*unit,up+(j+1)*unit},IM_COL32_BLACK);
    text(424,481,22,319,url.c_str(),ink);

    // Handset drawn in perspective, with a raised bezel and five keys.
    auto button=[&](float cx,float cy,float r){
        dot(cx,cy+3,r+3,ink);
        dot(cx,cy+3,r,IM_COL32(135,0,0,255));
        dot(cx,cy-1,r,IM_COL32(255,17,14,255));
        dot(cx-r*.34f,cy-r*.53f,r*.15f,IM_COL32(255,224,210,255));
    };
    const int handset=draw->VtxBuffer.Size;
    rect(786,177,177,318,27,ink);
    rect(789,180,171,312,24,IM_COL32(156,156,160,255));
    rect(780,169,177,319,27,ink);
    rect(783,172,171,313,24,white);
    rect(794,195,149,264,9,ink);
    rect(797,198,143,258,6,IM_COL32(235,236,240,255));
    rect(845,181,48,5,3,ink);
    dot(829,183,3,ink);
    rect(844,470,50,5,3,ink);
    button(868,256,43);
    text(868,257,25,74,"BUZZ!");
    constexpr ImU32 keys[]={IM_COL32(0,123,246,255),IM_COL32(255,138,0,255),
                            IM_COL32(0,192,60,255),IM_COL32(255,221,0,255)};
    for(int i=0;i<4;i++){
        const float yy=315+33*i;
        rect(808,yy,121,28,8,ink);
        rect(811,yy+3,115,22,5,keys[i]);
        rect(815,yy+4,107,3,1,IM_COL32(255,255,255,145));
    }
    for(int i=handset;i<draw->VtxBuffer.Size;++i){
        auto& p=draw->VtxBuffer[i].pos;
        const float dx=p.x-at(868,0).x,dy=p.y-at(0,330).y;
        p.x-=.22f*dy+dx*dy*.00021f/s;
        p.y+=.074f*dx;
    }
    for(int i=0;i<3;i++){
        draw->PathArcTo(at(776,319),(49+i*24)*s,2.52f,3.83f,24);
        draw->PathStroke(ink,0,10*s);
        draw->PathArcTo(at(776,319),(49+i*24)*s,2.52f,3.83f,24);
        draw->PathStroke(white,0,5*s);
    }
    text(640,566,30,1080,t.phoneReady);
    const float w=text(675,627,32,986,t.phoneContinue);
    const float bx=633-w*.5f;
    // Raised red buzzer in a white oval casing.
    const int icon=draw->VtxBuffer.Size;
    dot(bx,633,31,IM_COL32(175,175,180,255));
    dot(bx,628,31,white);
    button(bx,625,23);
    for(int i=icon;i<draw->VtxBuffer.Size;++i){
        auto& p=draw->VtxBuffer[i].pos;
        p.y=at(0,627).y+(p.y-at(0,627).y)*.73f;
    }
}
static std::string startup_url;
static bool startup_paused=false;
static void startup_tick(){
    if(startup_url.empty())return;
    static uint64_t next_check=0;
    if(menu_ticks()>=next_check){
        next_check=menu_ticks()+1000;
        const auto host=buzz_phone::host().status();
        if(!host.running || host.urls.empty() || host.urls.front().rfind("http://127.0.0.1:",0)==0)
            buzz_input::startup_card.visible=false;
        else startup_url=host.urls.front();
    }
    if(!buzz_input::startup_card.visible || menu.open()){
        buzz_input::startup_card.visible=false;
        startup_url.clear();
        if(startup_paused && !menu.open())pause_events(false);
        startup_paused=false;
    }
}
void draw_phone_pairing() {
    if(!phone_status.running){ImGui::TextWrapped("%s",strings().qr);return;}
    static std::string chosen;
    const auto& urls=phone_status.urls;
    if(urls.empty() || urls.front().rfind("http://127.0.0.1:",0)==0){
        chosen.clear();
        ImGui::TextWrapped("LAN / Wi-Fi - %s",strings().unavailable);
        ImGui::TextWrapped("%s",strings().network);
        return;
    }
    auto selected=std::find(urls.begin(),urls.end(),chosen);
    if(selected==urls.end())chosen.clear();
    size_t index=chosen.empty()?0:size_t(selected-urls.begin());
    auto label=[&](size_t i){return phone_status.interface_names[i]+"  /  "+urls[i];};
    if(urls.size()>1){
        ImGui::SetNextItemWidth(-1);
        if(ImGui::BeginCombo("##phone-address",label(index).c_str())) {
            for(size_t i=0;i<urls.size();++i){
                if(ImGui::Selectable(label(i).c_str(),i==index)){
                    index=i;
                    chosen=i?urls[i]:std::string{};
                }
            }
            ImGui::EndCombo();
        }
    }else ImGui::TextUnformatted(phone_status.interface_names.front().c_str());
    const auto& url=urls[index];
    static std::string encoded;
    static std::unique_ptr<qrcodegen::QrCode> qr;
    if(encoded!=url) {
        try {qr=std::make_unique<qrcodegen::QrCode>(qrcodegen::QrCode::encodeText(url.c_str(),qrcodegen::QrCode::Ecc::MEDIUM));encoded=url;}
        catch(const std::exception& e){qr.reset();status=e.what();}
    }
    if(qr) {
        const int modules=qr->getSize(),border=4;
        const float scale=std::max(1.0f,std::floor(std::min(ImGui::GetContentRegionAvail().x,260.0f*ui_scale)/(modules+border*2)));
        const float extent=scale*(modules+border*2);const auto p=ImGui::GetCursorScreenPos();auto* draw=ImGui::GetWindowDrawList();
        draw->AddRectFilled(p,ImVec2(p.x+extent,p.y+extent),IM_COL32_WHITE);
        for(int y=0;y<modules;++y)for(int x=0;x<modules;++x)if(qr->getModule(x,y)) {
            const ImVec2 at(p.x+(x+border)*scale,p.y+(y+border)*scale);
            draw->AddRectFilled(at,ImVec2(at.x+scale,at.y+scale),IM_COL32_BLACK);
        }
        ImGui::Dummy(ImVec2(extent,extent));
    }
    ImGui::TextWrapped("%s",strings().scan);
    if(ImGui::Button(strings().copy))ImGui::SetClipboardText(url.c_str());
    ImGui::TextWrapped("%s",url.c_str());
    ImGui::TextWrapped("%s",strings().network);
}
// The menu is laid out for a ~900 px tall window; larger windows (1440p,
// 4K, borderless) scale it up instead of showing a postage stamp.
// Android: from the screen density instead, so text and rows keep a
// readable, touchable physical size on a 6 inch 1080p screen.
float touch_target(){
#ifdef __ANDROID__
    static const float density=buzz_android_ui::density();
    return 48*density;
#else
    return 0;
#endif
}
float menu_scale(float height) {
#ifdef __ANDROID__
    (void)height;
    static const float density=buzz_android_ui::density();
    const float wanted=std::clamp(std::round(density*.75f*4.0f)/4.0f,1.0f,3.0f);
#else
    const float wanted=std::clamp(std::floor(height/900.0f*4.0f)/4.0f,1.0f,3.0f);
#endif
    if(wanted!=ui_scale) {
        auto& style=ImGui::GetStyle();style=base_style;style.ScaleAllSizes(wanted);style.FontScaleMain=wanted;
        ui_scale=wanted;
    }
    return ui_scale;
}

// Touch: a drag scrolls the list under the finger instead of pressing the
// row it started on. ImGui scrolls only by wheel or scrollbar by itself.
bool touch_dragged(){
    const float slop=12*ui_scale;
    return mobile_ui&&ImGui::GetIO().MouseDragMaxDistanceSqr[0]>slop*slop;
}
void touch_scroll(){
    if(!mobile_ui||!ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows|ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))return;
    if(ImGui::IsMouseDown(0)&&touch_dragged())ImGui::SetScrollY(ImGui::GetScrollY()-ImGui::GetIO().MouseDelta.y);
}
bool tap(const char* label,const ImVec2& size){
    const float room=(size.x>0?size.x:ImGui::GetContentRegionAvail().x+size.x)-2*ImGui::GetStyle().FramePadding.x;
    const float width=ImGui::CalcTextSize(label,nullptr,true).x;
    const bool shrink=room>0 && width>room;
    if(shrink)ImGui::PushFont(nullptr,ImGui::GetFontSize()*std::max(.65f,room/width)/ImGui::GetStyle().FontScaleMain);
    const bool pressed=ImGui::Button(label,size);
    if(shrink)ImGui::PopFont();
    return pressed&&!touch_dragged();
}
#ifdef BUZZ_PC_TROPHIES
void draw_trophy_rows(uint64_t earned,float ui,bool scroll_selection) {
    auto* font=ImGui::GetFont();
    for(int row=0;row<trophy_count;++row){
        const auto& trophy=buzz_trophies::catalog[row];
        const bool unlocked=(earned&trophy.bit())!=0;
        const bool selected=!menu.tabs_focused()&&menu.selection()==row;
        ImGui::PushID(row);
        const auto at=ImGui::GetCursorScreenPos();
        const float width=ImGui::GetContentRegionAvail().x,height=78*ui,pad=13*ui;
        ImGui::PushStyleColor(ImGuiCol_Header,ImVec4(.28f,.15f,.50f,1));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered,ImVec4(.25f,.19f,.43f,1));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive,ImVec4(.36f,.20f,.57f,1));
        auto* draw=ImGui::GetWindowDrawList();
        draw->AddRectFilled(at,ImVec2(at.x+width,at.y+height),IM_COL32(29,29,53,255),8*ui);
        if(ImGui::Selectable("##trophy",selected,ImGuiSelectableFlags_None,ImVec2(width,height))&&!touch_dragged())
            menu.select(row);
        ImGui::PopStyleColor(3);
        if(selected&&scroll_selection)ImGui::SetScrollHereY(.5f);
        const char* state=unlocked?strings().unlock:strings().locked;
        const float state_size=14*ui;
        const float state_width=font->CalcTextSizeA(state_size,FLT_MAX,0,state).x;
        const float title_width=font->CalcTextSizeA(20*ui,FLT_MAX,0,trophy.title).x;
        const float title_size=20*ui*std::clamp((width-state_width-3*pad)/std::max(title_width,1.0f),.5f,1.0f);
        draw->PushClipRect(at,ImVec2(at.x+width,at.y+height),true);
        draw->AddText(font,title_size,ImVec2(at.x+pad,at.y+9*ui),IM_COL32(245,242,255,255),trophy.title);
        draw->AddText(font,state_size,ImVec2(at.x+width-pad-state_width,at.y+12*ui),
            unlocked?IM_COL32(255,215,119,255):IM_COL32(180,178,205,255),state);
        draw->AddText(font,16*ui,ImVec2(at.x+pad,at.y+36*ui),IM_COL32(213,209,231,255),
            trophy.description,nullptr,std::max(1.0f,width-2*pad));
        draw->PopClipRect();
        ImGui::PopID();
    }
}

void draw_trophy_toast(const buzz_trophies::Trophy& trophy,uint64_t remaining) {
    const auto size=ImGui::GetIO().DisplaySize;
    if(size.x<240||size.y<130)return;
    const float ui=std::min(menu_scale(size.y),size.x/420.0f);
    const float fade=std::min({1.0f,float(remaining)/260.0f,
        float(buzz_trophies::Toast::duration_ms-remaining)/160.0f});
    const auto color=[fade](int r,int g,int b,int a=255){return IM_COL32(r,g,b,int(a*fade));};
    const float width=350*ui,height=72*ui,margin=20*ui;
    const ImVec2 high(size.x-margin,size.y-margin+(1-fade)*9*ui);
    const ImVec2 low(high.x-width,high.y-height);
    auto* draw=ImGui::GetForegroundDrawList();
    draw->AddRectFilled(ImVec2(low.x,low.y+4*ui),ImVec2(high.x,high.y+4*ui),color(0,0,0,112),12*ui);
    draw->AddRectFilled(low,high,color(23,20,43,248),12*ui);
    draw->AddRect(low,high,color(111,86,158),12*ui,0,ui);

    const ImVec2 center(low.x+36*ui,low.y+36*ui);
    const auto point=[&](float x,float y){return ImVec2(center.x+x*ui,center.y+y*ui);};
    const auto gold=color(255,212,116);
    draw->AddCircleFilled(center,23*ui,color(62,45,73));
    draw->AddRect(point(-12,-9),point(12,1),gold,3*ui,0,1.5f*ui);
    draw->AddRectFilled(point(-8,-12),point(8,4),gold,5*ui,ImDrawFlags_RoundCornersBottom);
    draw->AddLine(point(0,2),point(0,11),gold,2.5f*ui);
    draw->AddLine(point(-6,11),point(6,11),gold,2.5f*ui);

    auto* font=ImGui::GetFont();
    draw->AddText(font,14*ui,ImVec2(low.x+70*ui,low.y+14*ui),gold,strings().unlock);
    const float available=width-84*ui;
    const float title_width=font->CalcTextSizeA(22*ui,FLT_MAX,0,trophy.title).x;
    const float title_size=22*ui*std::min(1.0f,available/std::max(title_width,1.0f));
    draw->AddText(font,title_size,ImVec2(low.x+70*ui,low.y+35*ui),color(251,248,255),trophy.title);
}
#endif
#ifndef BUZZ_QUIZTV_DESKTOP
std::string modReason(const std::string& reason){
    const auto& t=buzz_pc::modStrings();
    if(reason=="Load order cycle or blocked by cycle")return t.cycle;
    if(reason=="Invalid patch index")return t.patch;
    for(const char* prefix:{"Missing, disabled or circular dependency: ","Blocked dependency: ","Conflicting ","Requires "}){
        if(reason.rfind(prefix,0)!=0)continue;
        auto detail=reason.substr(std::strlen(prefix));
        auto pos=detail.find(" (installed ");
        if(pos!=std::string::npos)detail.replace(pos,12," (");
        return std::string(prefix[0]=='C'?t.conflict:prefix[0]=='R'?t.required:t.dependency)+"  "+detail;
    }
    return reason;
}
bool mod_details=false;
int mod_row_count(){
    int rows=3; // local file, GitHub, load order
    for(const auto& [id,mod]:buzz_mods::catalog)rows+=1+int(mod.settings.size());
    return rows;
}
void mod_action(int row){
    const auto& tr=buzz_pc::modStrings();
    if(row<2){
        status=buzz_pc::openModManager(row==0?"file":"github")?
            tr.restart:
            tr.setup;
        return;
    }
    row-=2;
    for(const auto& [id,mod]:buzz_mods::catalog){
        auto root=buzz_mods::folder(id);
        const auto count=int(mod.settings.size());
        if(row<=count){
            std::error_code ec;
            bool ok=true;
            if(row==0){
                if(!mod.resources.issue.empty()){status=mod.resources.issue;return;}
                auto file=root/"disabled";
                if(std::filesystem::exists(file,ec))ok=std::filesystem::remove(file,ec);
                else if(!ec)ok=bool(std::ofstream(file)<<"1");
            }else{
                const auto& opt=mod.settings[row-1];
                auto file=root/("setting-"+opt.key);
                std::ifstream f(file);
                const bool value=f?f.get()=='1':opt.value;
                f.close();
                ok=bool(std::ofstream(file)<<int(!value));
            }
            status=ok&&!ec?std::string(tr.saved)+". "+tr.restart:
                tr.failed;
            return;
        }
        row-=count+1;
    }
    mod_details=!mod_details;
}
void draw_mods(float ui,bool scroll){
    const auto& tr=buzz_pc::modStrings();
    static std::string error;
    ImGui::PushStyleColor(ImGuiCol_TextDisabled,ImVec4(.72f,.72f,.85f,1));
    int row=0;
    auto button=[&](const std::string& label,float width,bool enabled=false){
        bool selected=!menu.tabs_focused()&&menu.selection()==row;
        ImGui::PushID(row);
        ImGui::PushStyleColor(ImGuiCol_Button,selected?ImVec4(.46f,.17f,.82f,1):
            enabled?ImVec4(.05f,.36f,.32f,1):ImVec4(.15f,.16f,.29f,1));
        if(tap(label.c_str(),ImVec2(width,36*ui))){menu.select(row);mod_action(row);}
        if(selected&&scroll)ImGui::SetScrollHereY(.5f);
        ImGui::PopStyleColor();
        ImGui::PopID();
        ++row;
    };
    float half=(ImGui::GetContentRegionAvail().x-ImGui::GetStyle().ItemSpacing.x)*.5f;
    button(std::string("+ ")+tr.install+" .buzzmod",half);
    ImGui::SameLine();
    button(std::string("GitHub / ")+tr.manage,half);
    ImGui::TextDisabled("%s",tr.restart);
    if(buzz_mods::catalog.empty())ImGui::TextWrapped("%s",tr.empty);
    for(const auto& [id,mod]:buzz_mods::catalog){
        ImGui::PushID(id.c_str());
        const auto root=buzz_mods::folder(id);
        std::error_code ec;
        const bool enabled=mod.resources.issue.empty()&&!std::filesystem::exists(root/"disabled",ec);
        auto p=ImGui::GetCursorScreenPos();
        auto* draw=ImGui::GetWindowDrawList();
        const float w=ImGui::GetContentRegionAvail().x;
        draw->AddRectFilled(p,{p.x+w,p.y+58*ui},IM_COL32(37,34,76,255),8*ui);
        const auto accent=mod.active?IM_COL32(78,225,199,255):IM_COL32(186,159,230,255);
        for(int i=0;i<4;i++){
            float x=p.x+(14+16*(i%2))*ui,y=p.y+(14+16*(i/2))*ui;
            draw->AddRectFilled({x,y},{x+12*ui,y+12*ui},i==3?IM_COL32(175,106,255,255):accent,3*ui);
        }
        ImGui::SetCursorScreenPos({p.x+56*ui,p.y+6*ui});
        std::string nameText=mod.localized(tr.code,"name",mod.name);
        if(auto pos=nameText.find("♫");pos!=std::string::npos)nameText.replace(pos,3,"audio");
        draw->PushClipRect(p,{p.x+w-138*ui,p.y+58*ui},true);
        ImGui::Text("%s   v%s",nameText.c_str(),mod.version.c_str());
        ImGui::SetCursorScreenPos({p.x+56*ui,p.y+30*ui});
        ImGui::TextDisabled("%s   /   %s",id.c_str(),mod.active?tr.active:tr.inactive);
        draw->PopClipRect();
        ImGui::SetCursorScreenPos({p.x+w-133*ui,p.y+11*ui});
        ImGui::BeginDisabled(!mod.resources.issue.empty());
        button(enabled?tr.on:tr.off,122*ui,enabled);
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos({p.x,p.y+62*ui});
        const auto desc=mod.localized(tr.code,"description",mod.description==buzz_mod_ui::catalog[0].classic?std::string(tr.classic):
            std::string_view(tr.code)=="pl"&&!mod.descriptionPl.empty()?mod.descriptionPl:mod.description);
        if(!desc.empty())ImGui::TextWrapped("%s",desc.c_str());
        if(!mod.reason.empty())ImGui::TextWrapped("%s",modReason(mod.reason).c_str());
        if(!std::filesystem::exists(root/"info",ec))ImGui::TextDisabled("%s",(std::string(tr.removed)+". "+tr.restart).c_str());
        else{
            std::ifstream live(root/"info");
            std::string name,version;
            if(std::getline(live,name)&&std::getline(live,version)&&version!=mod.version)
                ImGui::TextColored({1,.8f,.25f,1},"%s %s",tr.version,version.c_str());
        }
        if(mod.active) for(const auto& [key,label]:mod.stateLabels){
            if(label.empty())continue;
            const auto state=buzz_mods::stateChoice(id,key);
            ImGui::PushID(key.c_str());
            const auto title=mod.localized(tr.code,key,label=="Game language"?tr.language:label);
            if(ImGui::BeginCombo(title.c_str(),state.current.empty()?tr.ask:state.current.c_str())){
                if(ImGui::Selectable(tr.ask,state.current.empty()) &&
                   !buzz_mods::stateAction(id,key,"reset",""))error=std::string(tr.failed)+"  "+label;
                for(const auto& value:state.values)
                    if(ImGui::Selectable(value.c_str(),value==state.current) &&
                       !buzz_mods::stateAction(id,key,"save",value))error=std::string(tr.failed)+"  "+label;
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
        for(const auto& opt:mod.settings){
            std::ifstream f(root/("setting-"+opt.key));
            bool value=f?f.get()=='1':opt.value;
            f.close();
            const auto label=mod.localized(tr.code,opt.key,opt.label=="Host commentary"?tr.host:opt.label);
            button(label+"   /   "+(value?tr.on:tr.off),-1,value);
        }
        ImGui::Separator();
        ImGui::PopID();
    }
    button(tr.order,-1,mod_details);
    if(mod_details){
        int index=0;
        for(const auto& id:buzz_mods::order){
            const auto& mod=buzz_mods::catalog.at(id);
            ImGui::TextWrapped("%d. %s (%s %d)",++index,id.c_str(),tr.priority,mod.priority);
            for(const auto& event:mod.events)ImGui::BulletText("%s  %s",tr.event,event.c_str());
            for(const auto& hook:mod.hooks)ImGui::BulletText("%s",hook.c_str());
            for(const auto& patch:mod.patches)
                ImGui::TextWrapped("%s %s / %s",patch.op.c_str(),patch.archive.c_str(),patch.target.c_str());
        }
    }
    if(!error.empty())ImGui::TextUnformatted(error.c_str());
    ImGui::PopStyleColor();
}
#endif
void draw_menu() {
    const auto& tr=buzz_pc::modStrings();
    const auto& t=strings();
    auto& io=ImGui::GetIO();auto size=io.DisplaySize;
    const float ui=menu_scale(size.y);
#ifdef BUZZ_REVIVAL
    if(social.visible){social.draw(ui);return;}
#endif
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0,0),size,IM_COL32(4,5,20,200));
    // A phone gets the whole screen: the centred PC panel would waste a
    // third of a small display and shrink every touch target with it.
    const float margin=mobile_ui?8*ui:15;
    const float width=mobile_ui?size.x-2*margin:std::min(size.x-30,920.0f*ui),height=mobile_ui?size.y-2*margin:std::min(size.y-30,700.0f*ui);
    const float touch=touch_target();
    ImGui::SetNextWindowPos(ImVec2((size.x-width)*.5f,(size.y-height)*.5f));ImGui::SetNextWindowSize(ImVec2(width,height));
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(.045f,.035f,.12f,.98f));
    ImGui::Begin("Buzz PC settings",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoMove);
    auto p=ImGui::GetCursorScreenPos();const auto available=ImGui::GetContentRegionAvail();
    const float header=(mobile_ui?46:64)*ui;
    ImGui::GetWindowDrawList()->AddRectFilledMultiColor(p,ImVec2(p.x+available.x,p.y+header),IM_COL32(145,20,255,255),IM_COL32(75,35,180,255),IM_COL32(45,30,120,255),IM_COL32(100,30,210,255));
    const bool phones=menu.page()==buzz_pc::MenuPage::phones;
    if(menu.tab()==buzz_pc::MenuTab::phones)phone_status=buzz_phone::host().status();
    ImGui::SetCursorScreenPos(ImVec2(p.x+18*ui,p.y+(header-ImGui::GetFontSize())*.5f));
    const bool modsPage=menu.page()==buzz_pc::MenuPage::mods;
    ImGui::Text("BUZZ!  /  %s",modsPage?tr.mods:menu.page()==buzz_pc::MenuPage::trophies?tr.trophies:t.settings);
#ifdef BUZZ_REVIVAL
    if(buzz_social::available){
        ImGui::SetCursorScreenPos({p.x+available.x-183*ui,p.y+(header-42*ui)*.5f});
        if(ImGui::Button("RPCN   /   F8",{168*ui,42*ui}))toggle_social();
    }
#endif
#ifndef BUZZ_QUIZTV_DESKTOP
    menu.set_mod_rows(mod_row_count());
#endif
    ImGui::SetCursorScreenPos(ImVec2(p.x,p.y+header+14*ui));
    // Real model-driven tabs, shared by mouse, keyboard, pad and five-button
    // handset navigation. No ImGui tab-bar focus or keyboard-only shortcuts.
    const int tab_count=menu.tab_count();
    const float tab_width=(available.x-(tab_count-1)*ImGui::GetStyle().ItemSpacing.x)/tab_count;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(4*ui,6*ui));
    for(int tab=0;tab<tab_count;++tab){
        const bool active=int(menu.tab())==tab;
        ImGui::PushStyleColor(ImGuiCol_Button,active?ImVec4(.48f,.12f,.86f,1):ImVec4(.12f,.13f,.24f,1));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize,active&&menu.tabs_focused()?2*ui:0);

        if(tap(tr.tabs()[tab],ImVec2(tab_width,std::max(38*ui,touch)))&&binding_button<0){
            if(menu.page()==buzz_pc::MenuPage::narrator_confirm)narrator.stop();
            menu.set_tab(buzz_pc::MenuTab(tab));status.clear();
        }
        ImGui::PopStyleVar();ImGui::PopStyleColor();if(tab+1<tab_count)ImGui::SameLine();
    }
    ImGui::PopStyleVar();
    if(menu.page()==buzz_pc::MenuPage::controllers) {
        const bool first=buzz_input_physical_connected(0),second=buzz_input_physical_connected(1);
        const char* enabled=getenv("BUZZ_PHYSICAL_BUZZERS");
        const char* state=enabled&&std::strcmp(enabled,"0")==0?tr.off:
            buzz_hid_host_registered()?tr.on:t.unavailable;
        ImGui::TextDisabled("Buzz USB: %s | P1-4 %s | P5-8 %s | [beta]",
            state,first?tr.active:"-",second?tr.active:"-");
        if(second&&input.players==4)ImGui::TextWrapped("USB 2 / %s: 8  %s",t.slots,tr.restart);
    }
    if(menu.page()==buzz_pc::MenuPage::narrator_confirm){
        ImGui::TextWrapped("Piper / %s / %s",tr.language,narrator.detail.c_str());
    }else if(!menu.root()){
        const auto page=menu.page();
        ImGui::TextDisabled("%s",page==buzz_pc::MenuPage::bindings?t.bindings:
            page==buzz_pc::MenuPage::controller_options?t.advanced:
            page==buzz_pc::MenuPage::phone_seats?tr.phones:tr.quit);
    }
#ifdef BUZZ_PC_TROPHIES
    const bool trophies=menu.page()==buzz_pc::MenuPage::trophies;
    uint64_t earned=0;
    if(trophies){
        earned=buzz_trophies::progress.earned();
        int unlocked=0;
        for(const auto& trophy:buzz_trophies::catalog)if(earned&trophy.bit())++unlocked;
        ImGui::Text("%s  %d / %d",tr.trophies,unlocked,trophy_count);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram,ImVec4(.93f,.68f,.27f,1));
        ImGui::ProgressBar(float(unlocked)/trophy_count,ImVec2(-1,5*ui),"");
        ImGui::PopStyleColor();
    }
#endif
    // Footer: the action buttons, the status line and (PC) two help lines.
    const float footer=mobile_ui?(menu.root()?std::max(40*ui,touch)+ImGui::GetStyle().ItemSpacing.y:0)+2.2f*ImGui::GetTextLineHeightWithSpacing()
                                :(menu.root()?155:105)*ui;
    const float body_height=std::max(45*ui,ImGui::GetContentRegionAvail().y-footer);
    if(phones&&phone_status.running) {
        ImGui::BeginChild("pairing",ImVec2(std::max(160.0f*ui,available.x*.36f),body_height));draw_phone_pairing();touch_scroll();ImGui::EndChild();ImGui::SameLine();
    }
    ImGui::BeginChild("options",ImVec2(0,body_height));
    static int last_selection=-1;static buzz_pc::MenuPage last_page=buzz_pc::MenuPage::settings;
    static buzz_pc::MenuTab last_tab=buzz_pc::MenuTab::general;
    const bool scroll_selection=menu.selection()!=last_selection||menu.page()!=last_page||menu.tab()!=last_tab;
    if(menu.page()!=last_page||menu.tab()!=last_tab)ImGui::SetScrollY(0);
#ifdef BUZZ_PC_TROPHIES
    if(trophies)draw_trophy_rows(earned,ui,scroll_selection);
    else
#endif
#ifndef BUZZ_QUIZTV_DESKTOP
    if(menu.page()==buzz_pc::MenuPage::mods)draw_mods(ui,scroll_selection);
    else
#endif
    {
    const int rows=menu.option_rows();
    // Touch rows keep the platform's minimum target and scroll instead.
    const float row_height=mobile_ui?std::max(touch,ImGui::GetFontSize()+8*ui):
        std::clamp((ImGui::GetContentRegionAvail().y-rows*ImGui::GetStyle().ItemSpacing.y)/rows,27.0f*ui,41.0f*ui);
    // Fixed-height buttons must still leave enough room for the font. The
    // default 9px vertical padding clips 22px text in compact 27px rows.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(16*ui,std::max(0.0f,(row_height-ImGui::GetFontSize())*.5f)));
    for(int row=0;row<rows;++row) {
        ImGui::PushID(row);const bool selected=!menu.tabs_focused()&&menu.selection()==row;
        ImGui::PushStyleColor(ImGuiCol_Button,selected?ImVec4(.48f,.12f,.86f,1):ImVec4(.12f,.13f,.24f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.48f,.22f,.78f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImVec4(.67f,.28f,.96f,1));
        auto label=row_label(row);
        const bool adjustable=row_adjustable(row);
        const auto page_before=menu.page();const auto tab_before=menu.tab();
        const float adjust_width=std::max(44*ui,touch*1.2f),space=ImGui::GetStyle().ItemSpacing.x;
        if(adjustable){
            if(tap("-",ImVec2(adjust_width,row_height))){menu.select(row);act(buzz_pc::MenuAction::left);}
            ImGui::SameLine();
        }
        const float button_width=adjustable?ImGui::GetContentRegionAvail().x-adjust_width-space:-1;
        if(tap(label.c_str(),ImVec2(button_width,row_height))){menu.select(row);act(buzz_pc::MenuAction::accept);}
        if(selected&&scroll_selection)ImGui::SetScrollHereY(.5f);
        if(adjustable){ImGui::SameLine();if(tap("+",ImVec2(adjust_width,row_height))){menu.select(row);act(buzz_pc::MenuAction::right);}}
        ImGui::PopStyleColor(3);ImGui::PopID();
        if(!menu.open()||menu.page()!=page_before||menu.tab()!=tab_before)break;
    }
    ImGui::PopStyleVar();
    }
    last_selection=menu.selection();last_page=menu.page();last_tab=menu.tab();
    touch_scroll();
    ImGui::EndChild();
    if(menu.root()){
        const float button_width=(ImGui::GetContentRegionAvail().x-2*ImGui::GetStyle().ItemSpacing.x)/3;
        const int first=menu.option_rows();
        for(int i=0;i<3;++i){
            const bool selected=!menu.tabs_focused()&&menu.selection()==first+i;
            ImGui::PushStyleColor(ImGuiCol_Button,selected?ImVec4(.48f,.12f,.86f,1):ImVec4(.12f,.13f,.24f,1));

            const auto label=std::string(tr.footer()[i]);
            const auto page_before=menu.page();
            if(tap(label.c_str(),ImVec2(button_width,std::max(40*ui,touch)))){menu.select(first+i);act(buzz_pc::MenuAction::accept);}
            ImGui::PopStyleColor();
            if(!menu.open()||menu.page()!=page_before)break;
            if(i<2)ImGui::SameLine();
        }
    }
    if(menu.page()==buzz_pc::MenuPage::narrator_confirm)
        ImGui::TextWrapped("%s",t.voiceInfo);
    else if(menu.tab()==buzz_pc::MenuTab::general && narrator.phase==buzz_narrator::Control::error)
        ImGui::TextWrapped("%s",buzz_settings_ui::narratorError(t.code,narrator.detail));
    else if(!status.empty())ImGui::TextWrapped("%s",status.c_str());
    else if(menu.tab()==buzz_pc::MenuTab::graphics||menu.page()==buzz_pc::MenuPage::controllers)
        ImGui::TextDisabled("* %s",tr.restart);
    else if(phones&&!phone_status.error.empty())ImGui::TextWrapped("%s",phone_status.error.c_str());
    else ImGui::TextDisabled("%s",pause_guest&&host_pause?tr.paused:tr.running);
    // Wrapped: system fonts differ in width (Segoe UI, Noto Sans, DejaVu Sans).
    if(mobile_ui){ImGui::End();ImGui::PopStyleColor();return;} // touch and the device's pad need no key legend
    ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s",tr.select);
    if(modsPage||menu.page()==buzz_pc::MenuPage::trophies)ImGui::TextWrapped("%s",tr.navigate);
    else ImGui::TextWrapped("%s / %s  -  %s     %s",t.yellow,t.green,t.adjust,tr.navigate);
    ImGui::PopStyleColor();
    ImGui::End();ImGui::PopStyleColor();
}
void draw_performance(const ps3_host_overlay_frame& frame) {
    // A draw-list only HUD: no window, focus, mouse or controller navigation.
    const auto& io=ImGui::GetIO();
    const float scale=menu_scale(io.DisplaySize.y),font_size=18.0f*scale;
    const bool paused=ps3_host_get_paused()!=0;
    performance_sample.update(menu_ticks(),frame.game_frame,paused);
    if(performance_test&&test_stage==3&&performance_sample.ready) {
        fprintf(stderr,"[pc-menu] test: performance HUD fps=%.1f draws=%u render=%ux%u output=%ux%u\n",
            performance_sample.fps,frame.draw_calls,frame.render_width,frame.render_height,frame.width,frame.height);
        ++test_stage;
    }
    char fps[128],text[512];
    if(paused)std::snprintf(fps,sizeof fps,"FPS  --  (%s)",buzz_pc::modStrings().paused);
    else if(performance_sample.ready)std::snprintf(fps,sizeof fps,"FPS  %.1f",performance_sample.fps);
    else std::snprintf(fps,sizeof fps,"FPS  --");
    std::snprintf(text,sizeof text,"%s  /  %s\n%s  %u\n%s  %u x %u\n%s  %u x %u",
        frame.api==PS3_HOST_OVERLAY_METAL?"Metal":frame.api==PS3_HOST_OVERLAY_VULKAN?"Vulkan":"D3D12",fps,strings().draws,frame.draw_calls,
        strings().resolution,frame.render_width,frame.render_height,strings().output,frame.width,frame.height);
    auto* font=ImGui::GetFont();
    const auto extent=font->CalcTextSizeA(font_size,FLT_MAX,0,text);
    const float pad=10*scale,margin=12*scale;
    const ImVec2 high(io.DisplaySize.x-margin,margin+extent.y+2*pad);
    const ImVec2 low(std::max(margin,high.x-extent.x-2*pad),margin);
    auto* draw=ImGui::GetForegroundDrawList();
    draw->AddRectFilled(low,high,IM_COL32(8,9,24,215),7*scale);
    draw->AddText(font,font_size,ImVec2(low.x+pad,low.y+pad),IM_COL32(235,242,255,255),text);
}
// One round controller button: dark face, ring in the board's colour, white
// symbol. PlayStation face buttons are drawn as shapes, everything else as text.
void draw_pad_button(ImDrawList* draw,ImVec2 c,float r,uint16_t mask,PadKind kind,ImU32 ring,float alpha){
    const ImU32 white=IM_COL32(245,247,255,int(255*alpha));
    draw->AddCircleFilled(c,r,IM_COL32(14,16,34,int(225*alpha)),40);
    draw->AddCircle(c,r,ring,40,std::max(2.0f,r*0.14f));
    const float s=r*0.48f,line=std::max(1.5f,r*0.12f);
    if(kind==PadKind::playstation&&(mask==0x8000||mask==0x4000||mask==0x2000||mask==0x1000)) {
        if(mask==0x8000)draw->AddTriangle(ImVec2(c.x,c.y-s),ImVec2(c.x-s*0.95f,c.y+s*0.65f),ImVec2(c.x+s*0.95f,c.y+s*0.65f),white,line);
        else if(mask==0x4000)draw->AddRect(ImVec2(c.x-s*0.75f,c.y-s*0.75f),ImVec2(c.x+s*0.75f,c.y+s*0.75f),white,0,0,line);
        else if(mask==0x2000)draw->AddCircle(c,s*0.85f,white,32,line);
        else {draw->AddLine(ImVec2(c.x-s*0.75f,c.y-s*0.75f),ImVec2(c.x+s*0.75f,c.y+s*0.75f),white,line);
              draw->AddLine(ImVec2(c.x+s*0.75f,c.y-s*0.75f),ImVec2(c.x-s*0.75f,c.y+s*0.75f),white,line);}
        return;
    }
    const bool ps=kind==PadKind::playstation;
    const char* text=mask==0x8000?"Y":mask==0x4000?"X":mask==0x2000?"B":mask==0x1000?"A":
        mask==0x100?(ps?"L1":"LB"):mask==0x200?(ps?"R1":"RB"):mask==0x300?(ps?"L1":"LB"):
        mask==0x10?(ps?"OPT":"START"):mask==0x20?(ps?"SHR":"BACK"):mask==0x40?(ps?"L3":"LS"):mask==0x80?(ps?"R3":"RS"):nullptr;
    if(mask==1||mask==2||mask==4||mask==8) { // D-pad: an arrow
        const ImVec2 d=mask==1?ImVec2(0,-1):mask==2?ImVec2(0,1):mask==4?ImVec2(-1,0):ImVec2(1,0);
        const ImVec2 n(-d.y,d.x);
        draw->AddTriangleFilled(ImVec2(c.x+d.x*s,c.y+d.y*s),ImVec2(c.x-d.x*s*0.6f+n.x*s*0.8f,c.y-d.y*s*0.6f+n.y*s*0.8f),
                                ImVec2(c.x-d.x*s*0.6f-n.x*s*0.8f,c.y-d.y*s*0.6f-n.y*s*0.8f),white);
        return;
    }
    if(!text)return;
    auto* font=ImGui::GetFont();
    const float size=r*(std::strlen(text)>2?0.62f:std::strlen(text)>1?0.85f:1.15f);
    const auto extent=font->CalcTextSizeA(size,FLT_MAX,0,text);
    draw->AddText(font,size,ImVec2(c.x-extent.x*0.5f,c.y-extent.y*0.5f),white,text);
}
// Button icons beside the game's answer boards (setting "button hints").
// Returns false when there is nothing to show, so no overlay frame is drawn.
bool button_hints_visible(){
    if constexpr (!buzz_pc::world_features)return false;
    if(menu.open()||!buzz_pc_button_hints_enabled())return false;
    bool any_pad=false;for(unsigned i=0;i<4;++i)any_pad|=buzz_input_pad_kind(i)!=PadKind::none;
    if(!any_pad)return false;
    for(const auto& board:buzz_hints::visible_boards())if(board)return true;
    return false;
}
void draw_button_hints(const ps3_host_overlay_frame& frame){
    if constexpr (!buzz_pc::world_features)return;
    // Symbols follow the connected pads and the first connected pad's mapping.
    const auto config=buzz_input_current_config();
    bool kinds[3]{};int slot=-1;
    for(unsigned i=0;i<4;++i){const auto k=buzz_input_pad_kind(i);if(k==PadKind::none)continue;kinds[unsigned(k)]=true;if(slot<0)slot=int(i);}
    if(slot<0)return;
    const auto& io=ImGui::GetIO();
    const float fx=io.DisplayFramebufferScale.x>0?io.DisplayFramebufferScale.x:1,fy=io.DisplayFramebufferScale.y>0?io.DisplayFramebufferScale.y:1;
    const auto fit=ps3_host_fit_rect(frame.width,frame.height,frame.render_width?frame.render_width:1280,frame.render_height?frame.render_height:720);
    auto* draw=ImGui::GetForegroundDrawList();
    const auto boards=buzz_hints::visible_boards();
    for(int b=0;b<buzz_hints::board_count;++b){
        if(!boards[size_t(b)])continue;
        const auto& box=*boards[size_t(b)];
        const float left=(fit.x+box.left*fit.width)/fx,right=(fit.x+box.right*fit.width)/fx;
        const float top=(fit.y+box.top*fit.height)/fy,bottom=(fit.y+box.bottom*fit.height)/fy;
        const float height=bottom-top;(void)left;
        const float r=height*0.36f,cy=(top+bottom)*0.5f;
        const ImU32 ring=IM_COL32(int(buzz_hints::colors[b][0]*255),int(buzz_hints::colors[b][1]*255),int(buzz_hints::colors[b][2]*255),255);
        const uint16_t mask=config.pad_buttons[buzz_hints::wire_button[b]];
        float cx=right+r*1.35f;
        for(PadKind kind:{PadKind::playstation,PadKind::xbox}){
            if(!kinds[unsigned(kind)])continue;
            draw_pad_button(draw,ImVec2(cx,cy),r,mask,kind,ring,1.0f);
            cx+=r*2.3f;
        }
    }
}
void test_actions() {
    // Explicit test mode only; this is internal menu input, never desktop input.
    if(!test_mode)return;
    const auto now=menu_ticks();if(!first_frame)first_frame=now;
    if(now-first_frame<test_delay_ms)return;
    const auto elapsed=now-first_frame-test_delay_ms;
    if(tabs_test) {
        // Exercise the real configured-key handler, not desktop input. The
        // same colour actions drive physical handsets; no hardware is assumed.
        const auto press=[](unsigned color,unsigned count=1,unsigned player=0){
            for(unsigned i=0;i<count;++i)key_down(input.keys[player][color],false);
        };
        const auto verify=[](bool ok,const char* step){fprintf(stderr,"[pc-menu] test: tabs %s %s\n",step,ok?"PASS":"FAILED");};
        if(test_stage==0&&elapsed>=1000){navigate(buzz_pc::MenuAction::toggle);++test_stage;}
        if(test_stage==1&&elapsed>=2500){press(2);verify(menu.tab()==buzz_pc::MenuTab::display&&menu.tabs_focused(),"Display");press(0);press(4);++test_stage;}
        if(test_stage==2&&elapsed>=4000){press(2);verify(menu.tab()==buzz_pc::MenuTab::graphics,"Graphics");press(0);press(4);++test_stage;}
        if(test_stage==3&&elapsed>=5500){
            press(2);press(0);press(0);verify(menu.page()==buzz_pc::MenuPage::bindings,"Bindings");
            press(3,7);press(0);verify(menu.page()==buzz_pc::MenuPage::controllers,"Controls-back");press(4);++test_stage;
        }
        if(test_stage==4&&elapsed>=7000){
            press(2);press(0);press(3,4);press(0);verify(menu.page()==buzz_pc::MenuPage::phone_seats,"Phone-seats");
            press(3,8);press(0);verify(menu.page()==buzz_pc::MenuPage::phones,"Phones-back");press(4);++test_stage;
        }
        if(test_stage==5&&elapsed>=8500){
            if(menu.world_features()){press(2);verify(menu.page()==buzz_pc::MenuPage::mods,"Mods");}
            if(trophy_count){press(2);verify(menu.page()==buzz_pc::MenuPage::trophies,"Trophies");}
            press(2);press(0);press(4,1,1);verify(menu.tab()==buzz_pc::MenuTab::general&&menu.tabs_focused(),"Player-2-keys");press(0);++test_stage;
        }
        if(test_stage==6&&elapsed>=10000){
            press(3,2);press(0);press(3,menu.option_rows()-2);press(0);press(3);press(0);
            verify(!menu.open()&&buzz_pc_performance_overlay_enabled(),"HUD-save-resume");++test_stage;
        }
        return;
    }
    if(performance_test) {
        if(test_stage==0&&elapsed>=1000){navigate(buzz_pc::MenuAction::toggle);++test_stage;}
        if(test_stage==1&&elapsed>=2000){menu.select_setting(buzz_pc::row_performance_overlay);act(buzz_pc::MenuAction::accept);++test_stage;}
        if(test_stage==2&&elapsed>=3000){navigate(buzz_pc::MenuAction::toggle);++test_stage;}
        if(test_stage==4&&elapsed>=12000){navigate(buzz_pc::MenuAction::toggle);menu.select_setting(buzz_pc::row_performance_overlay);act(buzz_pc::MenuAction::accept);++test_stage;}
        if(test_stage==5&&elapsed>=13000){navigate(buzz_pc::MenuAction::toggle);++test_stage;}
        if(test_stage==6&&elapsed>=15000){navigate(buzz_pc::MenuAction::toggle);menu.select_setting(buzz_pc::row_performance_overlay);act(buzz_pc::MenuAction::accept);save_all();++test_stage;}
        if(test_stage==7&&elapsed>=16000){navigate(buzz_pc::MenuAction::toggle);++test_stage;fprintf(stderr,"[pc-menu] test: performance toggle OFF/ON/save completed\n");}
        return;
    }
    if(frame_limit_test) {
        // Repeated live changes through the real menu, with no settings save.
        const unsigned phase=unsigned(elapsed/15000);
        if(test_stage<=phase) {
            constexpr unsigned limits[]={0,30,60};
            const unsigned limit=limits[phase%3];
            navigate(buzz_pc::MenuAction::toggle);
            menu.select_setting(buzz_pc::row_frame_lock);
            for(unsigned i=0;i<3&&preferences.fps_limit!=limit;++i)act(buzz_pc::MenuAction::accept);
            navigate(buzz_pc::MenuAction::toggle);
            fprintf(stderr,"[pc-menu] test: frame limit=%u active=%u elapsed=%llums\n",limit,ps3_host_get_frame_limit(),elapsed);
            test_stage=phase+1;
        }
        return;
    }
    if(pause_test) {
        if(std::string(getenv("BUZZ_PC_MENU_TEST"))=="narrator"){
            // Exercise the overlay but never confirm a network operation.
            if(test_stage==0){
                navigate(buzz_pc::MenuAction::toggle);
                menu.select_setting(buzz_pc::row_narrator);
                ++test_stage;
            }
            if(test_stage==1 && elapsed>=3000){
                act(buzz_pc::MenuAction::accept);
                ++test_stage;
            }
            return;
        }
        if(std::string(getenv("BUZZ_PC_MENU_TEST"))=="mods"){
            if(test_stage==0){
                navigate(buzz_pc::MenuAction::toggle);
                menu.set_tab(buzz_pc::MenuTab::mods);
                menu.enter_options();
                ++test_stage;
            }
            return;
        }
        // Hold the menu over gameplay: the game should pause behind it.
        if(test_stage==0){navigate(buzz_pc::MenuAction::toggle);++test_stage;}
        if(test_stage==1&&elapsed>=8000){key_down(27,false);++test_stage;fprintf(stderr,"[pc-menu] test: pause hold completed\n");}
        return;
    }
    if(test_stage==0&&elapsed>=2500){navigate(buzz_pc::MenuAction::toggle);++test_stage;}
    if(test_stage==1&&elapsed>=3500){menu.select(0);act(buzz_pc::MenuAction::left);++test_stage;}
    if(test_stage==2&&elapsed>=4500){
        menu.select_setting(buzz_pc::row_frame_lock);
        for(unsigned i=0;i<3;++i){
            act(buzz_pc::MenuAction::accept);
            if(preferences.fps_limit==30)break;
        }
        ++test_stage;
    }
    if(test_stage==3&&elapsed>=5500){input.pulse_ms=260;save_all();++test_stage;}
    if(test_stage==4&&elapsed>=9000){key_down(27,false);++test_stage;}
    if(test_stage==5&&elapsed>=9500){key_down(27,false);++test_stage;}
    if(test_stage==6&&elapsed>=10500){menu.set_tab(buzz_pc::MenuTab::controllers);menu.enter_options();++test_stage;}
    if(test_stage==7&&elapsed>=11500){menu.select(menu.rows()-1);++test_stage;fprintf(stderr,"[pc-menu] test: controllers page, last row selected\n");}
    if(test_stage==8&&elapsed>=13000){key_down(8,false);key_down(27,false);++test_stage;fprintf(stderr,"[pc-menu] test: keyboard close/reopen and controller page completed\n");}
}
#if defined(BUZZ_STUDIO_CONTROLS) && !defined(__ANDROID__)
std::string studio_device(const ps3_host_overlay_frame& frame) {
#ifdef BUZZ_EXPERIMENTAL_VULKAN
    if(frame.api==PS3_HOST_OVERLAY_VULKAN && frame.vulkan) {
        const auto& vk=*frame.vulkan;
        auto get=reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
            vk.get_instance_proc_addr(vk.instance,"vkGetPhysicalDeviceProperties"));
        if(get) {
            VkPhysicalDeviceProperties info{};
            get(static_cast<VkPhysicalDevice>(vk.physical_device),&info);
            return "vk-"+std::to_string(info.vendorID)+"-"+std::to_string(info.deviceID)+"-"+std::to_string(info.driverVersion);
        }
    }
#endif
#ifdef _WIN32
    if(frame.api==PS3_HOST_OVERLAY_D3D12 && frame.device) {
        auto id=static_cast<ID3D12Device*>(frame.device)->GetAdapterLuid();
        return "dx-"+std::to_string(id.HighPart)+"-"+std::to_string(id.LowPart);
    }
#endif
    return {};
}

void update_studio(const ps3_host_overlay_frame& frame) {
    using Profile=buzz::StudioProfile;
    static buzz_pc::StudioCalibration calibration;
    static unsigned width=0,height=0,rw=0,rh=0,players=0;
    static void* device=nullptr;
    static std::string key;
    static std::filesystem::path file;
    const auto count=buzz::studio_players.load();
    if(!count || preferences.studio_effects || preferences.studio_profile!=Profile::automatic ||
       buzz::default_studio_effects()) {
        calibration.restart();
        return;
    }
    const unsigned target=preferences.fps_limit ? preferences.fps_limit : 60;
    if(width!=frame.width || height!=frame.height || rw!=frame.render_width || rh!=frame.render_height ||
       device!=frame.device || target!=calibration.target || count!=players) {
        players=count;
        device=frame.device;
        width=frame.width; height=frame.height; rw=frame.render_width; rh=frame.render_height;
        calibration={};
        calibration.target=target;
        key=studio_device(frame);
        if(!key.empty()) {
            key+="-v1-"+std::to_string(width)+"x"+std::to_string(height)+"-"+std::to_string(rw)+"x"+
                std::to_string(rh)+"-"+std::to_string(target);
            std::error_code ec;
            file=std::filesystem::current_path(ec)/("studio-auto-"+std::to_string(count)+".cache");
            if(ec)key.clear();
            else {
                std::ifstream input(file);
                std::string saved;
                unsigned profile=0;
                if(input>>saved>>profile && key==saved && profile>=1 && profile<=3) {
                    calibration.choice=Profile(profile);
                    calibration.confirmed=true;
                }
            }
        }
        buzz::automatic_choice.store(calibration.choice);
        buzz::active_studio_effects().store(buzz::profile_effects(calibration.choice));
        fprintf(stderr,"[studio] auto start %s target=%u key=%s\n",buzz::profile_name(calibration.choice),target,key.c_str());
    }
    if(!calibration.sample(menu_ticks(),frame.game_frame,
            !menu.open() && frame.draw_calls>50))return;
    buzz::automatic_choice.store(calibration.choice);
    buzz::active_studio_effects().store(buzz::profile_effects(calibration.choice));
    fprintf(stderr,"[studio] auto selected %s target=%u\n",buzz::profile_name(calibration.choice),target);
    if(!key.empty()) {
        try { buzz_pc_write_file_atomic(file,key+" "+std::to_string(unsigned(calibration.choice))+"\n"); }
        catch(const std::exception& e){fprintf(stderr,"[studio] cannot cache calibration: %s\n",e.what());}
    }
}
#endif

void draw(const ps3_host_overlay_frame* frame) {
#if defined(BUZZ_STUDIO_CONTROLS) && !defined(__ANDROID__)
    update_studio(*frame);
#endif
    if(failed)return;
#ifdef __APPLE__
    process_mac_events(*frame);
#else
    window=static_cast<decltype(window)>(frame->window);
#endif
    narrator.poll();
    if(menu.open() && menu.tab()==buzz_pc::MenuTab::general &&
       menu.page()==buzz_pc::MenuPage::settings && narrator.phase==buzz_narrator::Control::consent)
        menu.show(buzz_pc::MenuPage::narrator_confirm);
#ifdef BUZZ_REVIVAL
    social.update(menu_ticks(),buzz_pc::modStrings().code);
    if(buzz_social::prompt==buzz_social::Requested){
        buzz_social::prompt=buzz_social::Showing;
        if(!social.visible)toggle_social();
    }
    if(buzz_social::prompt==buzz_social::Showing && !social.visible){
        buzz_social::prompt=buzz_social::Idle;
        if(menu.open())navigate(buzz_pc::MenuAction::toggle);
    }
#endif
    phone_control(buzz_phone::host().take_menu_command());
    test_actions();controller();startup_tick();
    const bool show_performance=buzz_pc_performance_overlay_enabled();
    if(!show_performance)performance_sample.reset();
    const bool show_hints=button_hints_visible();
    buzz_caption::available=true;
    const auto caption=buzz_caption::snapshot();
    const auto scene=buzz_scene::snapshot();
#if defined(BUZZ_EXPERIMENTAL_VULKAN) && !defined(__ANDROID__)
    // A label drawn on the last pre-studio frames remains readable during
    // compilation. Android has an independent, animated UI-thread indicator.
    static bool studio_ready=false;
    if(frame->draw_calls>50)studio_ready=true;
    const bool loading=!studio_ready && buzz::studio_menu_requested.load() && !menu.open() && startup_url.empty();
#else
    constexpr bool loading=false;
#endif
#ifdef BUZZ_PC_TROPHIES
    const auto now=menu_ticks();
    const auto* trophy=trophy_toast.update(buzz_trophies::progress,now);
    const bool show_trophy=trophy!=nullptr;
#else
    constexpr bool show_trophy=false;
#endif
#ifdef BUZZ_REVIVAL
    if(!loading&&startup_url.empty()&&menu_ticks()>=social.until&&!menu.open()&&!show_performance&&!show_hints&&!show_trophy&&caption.title.empty()&&!scene)return;
    if(!initialized&&!init(*frame)){release_resources();buzz_caption::available=false;failed=true;buzz_input::startup_card.visible=false;buzz_social::overlayReady=false;buzz_social::prompt=buzz_social::Idle;menu.close();pause_events(false);capture();buzz_input_enable_menu(false);fprintf(stderr,"[pc-menu] overlay init FAILED\n");return;}
#else
    if(!loading&&startup_url.empty()&&!menu.open()&&!show_performance&&!show_hints&&!show_trophy&&caption.title.empty()&&!scene)return;
    if(!initialized&&!init(*frame)){release_resources();buzz_caption::available=false;failed=true;buzz_input::startup_card.visible=false;menu.close();pause_events(false);capture();buzz_input_enable_menu(false);fprintf(stderr,"[pc-menu] overlay init FAILED\n");return;}
#endif
    if(!startup_url.empty()&&!startup_paused){
        pause_events(true);
        startup_paused=true;
    }
    const auto draw_widgets=[&]{
#ifdef BUZZ_REVIVAL
        auto& io=ImGui::GetIO();
        if(social.visible)io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
        else io.ConfigFlags&=~ImGuiConfigFlags_NavEnableKeyboard;
#endif
        ImGui::NewFrame();
#ifdef BUZZ_REVIVAL
        social.notification(menu_ticks());
#endif
        buzz_caption::draw(caption);
        buzz_scene::draw(scene);
        if(!startup_url.empty())draw_phone_card(startup_url);
        else if(menu.open())draw_menu();
        if(show_hints)draw_button_hints(*frame);
        if(show_performance)draw_performance(*frame);
        if(loading) {
            const auto display=ImGui::GetIO().DisplaySize;
            auto* font=ImGui::GetFont();
            const auto* label=strings().loading;
            const float size=20*menu_scale(display.y);
            const auto extent=font->CalcTextSizeA(size,FLT_MAX,0,label);
            ImGui::GetForegroundDrawList()->AddText(font,size,
                ImVec2((display.x-extent.x)*0.5f,display.y-3*size),IM_COL32_WHITE,label);
        }
#ifdef BUZZ_PC_TROPHIES
        if(trophy)draw_trophy_toast(*trophy,trophy_toast.remaining(now));
#endif
        ImGui::Render();
    };
#ifdef BUZZ_EXPERIMENTAL_VULKAN
    if(frame->api==PS3_HOST_OVERLAY_VULKAN) {
        ImGui_ImplVulkan_NewFrame();
#ifdef _WIN32
        ImGui_ImplWin32_NewFrame();
#else
        ImGui_ImplSDL2_NewFrame();
#endif
        auto& io=ImGui::GetIO();io.DisplayFramebufferScale=ImVec2(frame->width/io.DisplaySize.x,frame->height/io.DisplaySize.y);
        draw_widgets();
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(),static_cast<VkCommandBuffer>(frame->commands));
        return;
    }
#endif
#ifdef _WIN32
    ImGui_ImplDX12_NewFrame();ImGui_ImplWin32_NewFrame();
    auto& io=ImGui::GetIO();io.DisplayFramebufferScale=ImVec2(frame->width/io.DisplaySize.x,frame->height/io.DisplaySize.y);
    draw_widgets();
    auto commands=static_cast<ID3D12GraphicsCommandList*>(frame->commands);
    commands->SetDescriptorHeaps(1,&descriptors);D3D12_CPU_DESCRIPTOR_HANDLE rtv{frame->rtv};commands->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(),commands);
#elif defined(__APPLE__)
    buzz_mac_overlay_render(*frame, [](const ps3_host_overlay_frame& metal) {
#ifdef BUZZ_REVIVAL
        if(social.visible)ImGui::GetIO().ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
        else ImGui::GetIO().ConfigFlags&=~ImGuiConfigFlags_NavEnableKeyboard;
#endif
        if(!startup_url.empty())draw_phone_card(startup_url);
        else if(menu.open())draw_menu();
#ifdef BUZZ_REVIVAL
        social.notification(menu_ticks());
#endif
        if(button_hints_visible())draw_button_hints(metal);
        if(buzz_pc_performance_overlay_enabled())draw_performance(metal);
    });
#endif
}
void shutdown() {
    buzz_phone::host().stop();
    ps3_host_set_paused(0);
    buzz_hid_host_shutdown();
    buzz_input_enable_menu(false);
    release_resources();
}
}
#ifdef __APPLE__
bool buzz_mac_overlay_visible() {
    return mac_menu_visible.load(std::memory_order_relaxed);
}
#ifdef BUZZ_REVIVAL
void buzz_mac_overlay_text(unsigned unit){
    std::lock_guard lock(mac_input_mutex);
    mac_input.push_back({MacEventKind::text,unit});
}
#endif
void buzz_mac_overlay_key(unsigned key, bool repeat) {
    std::lock_guard lock(mac_input_mutex);
    mac_input.push_back({MacEventKind::key,key,repeat});
}
void buzz_mac_overlay_pointer(float x,float y,int button,bool down) {
    std::lock_guard lock(mac_input_mutex);
    if(button<0&&!mac_input.empty()&&mac_input.back().kind==MacEventKind::pointer&&mac_input.back().button<0) {
        mac_input.back().x=x;mac_input.back().y=y;
    } else {
        mac_input.push_back({MacEventKind::pointer,0,down,x,y,button});
    }
}
void buzz_mac_overlay_focus_lost() {
    std::lock_guard lock(mac_input_mutex);
    mac_input.push_back({MacEventKind::focus_lost});
}
#endif
void buzz_pc_overlay_register(){
    preferences=buzz_pc_requested_preferences();
    const char* enabled=getenv("BUZZ_PC_OVERLAY");menu_ui_enabled=!(enabled&&std::string(enabled)=="0");
    // BUZZ_PC_MENU_PAUSE=0: leave the game running behind the menu.
    const char* pause=getenv("BUZZ_PC_MENU_PAUSE");pause_guest=!(pause&&std::string(pause)=="0");
    const char* test=getenv("BUZZ_PC_MENU_TEST");
    frame_limit_test=test&&std::string(test)=="frame-limit";
    performance_test=test&&std::string(test)=="performance";
    tabs_test=test&&std::string(test)=="tabs";
    test_mode=test&&(std::string(test)=="1"||std::string(test)=="pause"||frame_limit_test||performance_test||tabs_test);pause_test=test_mode&&std::string(test)=="pause";
    if(buzz_pc::world_features&&test&&(std::string(test)=="mods" || std::string(test)=="narrator"))test_mode=pause_test=true;
    if(const char* delay=getenv("BUZZ_PC_MENU_TEST_DELAY_MS"))test_delay_ms=strtoull(delay,nullptr,10);
#ifdef __APPLE__
    const ps3_host_overlay_hooks hooks{nullptr,menu_ui_enabled?draw:nullptr,shutdown};
#else
    const ps3_host_overlay_hooks hooks{message,menu_ui_enabled?draw:nullptr,shutdown};
#endif
    if(menu_ui_enabled&&preferences.phone_buzzers&&preferences.phone_startup_qr&&!getenv("BUZZ_NO_VIRTUAL_BUZZER")){
        const auto host=buzz_phone::host().status();
        if(host.running && !host.urls.empty() && host.urls[0].rfind("http://127.0.0.1:",0)!=0){
            startup_url=host.urls[0];
            buzz_input::startup_card.visible=true;
        }
    }
    buzz_phone::menu_available=menu_ui_enabled;
#ifdef BUZZ_REVIVAL
    buzz_social::overlayReady=menu_ui_enabled;
#endif
    ps3_host_set_overlay(&hooks);
    buzz_input_enable_menu(menu_ui_enabled);
}
#else
void buzz_pc_overlay_register(){}
#endif

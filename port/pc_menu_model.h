#pragma once
#include <algorithm>
#include <cstdint>
#include "pc_settings.h"
#include "buzzer_input.h"
namespace buzz_pc {
enum class MenuAction {toggle,up,down,left,right,accept,back};
enum class MenuPage {settings,controllers,quit_confirm,phones,bindings,controller_options,phone_seats,mods,trophies,narrator_confirm};
enum class MenuTab {general,display,graphics,controllers,phones,mods,trophies,count};
inline constexpr const char* menu_tab_names[]={"General","Display","Graphics","Controls","Phones","Mods","Trophies"};
// Same five colours for physical handsets and configured keyboard buzzers.
inline MenuAction buzzer_menu_action(unsigned button){
    return button==1?MenuAction::accept:button==2?MenuAction::left:
        button==4?MenuAction::right:button==8?MenuAction::down:MenuAction::up;
}
inline unsigned buzzer_menu_key(const buzz_input::Config& config,unsigned key){
    if(key)for(unsigned player=0;player<config.players;++player)for(unsigned color=0;color<5;++color)
        if(config.keys[player][color]==key)return 1u<<color;
    return 0;
}
// Raw XInput-style bits only, with no OS polling: shared by the host menu and
// synthetic tests. START is intercepted before gameplay by the input adapter.
class MenuPadNavigation {
    uint16_t previous_=0;
    uint64_t repeat_due_=0;
public:
    void reset(){previous_=0;repeat_due_=0;}
    uint16_t sample(uint16_t buttons,uint64_t now){
        const auto pressed=uint16_t(buttons&~previous_);
        uint16_t arrows=uint16_t(pressed&15);
        if(pressed&15)repeat_due_=now+350;
        else if((buttons&15)&&now>=repeat_due_){arrows=uint16_t(buttons&15);repeat_due_=now+110;}
        if(!(buttons&15))repeat_due_=0;
        previous_=buttons;
        return uint16_t(arrows|(pressed&(0x1000|0x100|0x200|0x2000)));
    }
};
// Settings page rows. Display (window/swapchain) size and the internal
// render resolution are separate rows: one is live, one needs a restart.
enum SettingsRow {row_volume,row_frame_lock,row_performance_overlay,row_display_mode,row_window_size,row_aspect_ratio,row_render_scale,row_upscaler,row_sharpness,row_texture_replace,row_texture_dump,row_texture_auto,row_studio_profile,row_studio_reflections,row_studio_bloom,row_studio_audience,row_offline,
    // Android only: the GPU driver belongs with the graphics settings.
    row_gpu_driver,row_gpu_install,row_gpu_remove,
    row_narrator,row_narrator_volume,row_save,row_return,row_quit,row_settings_count};
// Cycle a window size through Default (0x0), the presets of the chosen aspect
// ratio and, when the current size is none of those, that size kept in its
// place (a custom size, or a preset of another shape).
inline Size next_window_size(Size current,int direction,AspectRatio aspect=AspectRatio::wide16x9){
    Size list[1+sizeof(window_presets)/sizeof(window_presets[0])+1]{};int count=1;
    for(auto p:window_presets)if(size_aspect_ratio(p)==aspect)list[count++]=p;
    int index=-1;
    for(int i=0;i<count;++i)if(list[i].width==current.width&&list[i].height==current.height)index=i;
    if(index<0){list[count]=current;index=count++;} // the extra entry sits last
    index=((index+direction)%count+count)%count;
    return list[index];
}
inline unsigned next_render_scale(unsigned current,int direction){
    constexpr int presets=int(sizeof(render_scale_presets)/sizeof(render_scale_presets[0]));
    int index=0;
    for(int i=0;i<presets;++i)if(render_scale_presets[i]<=current)index=i;
    if(render_scale_presets[index]!=current&&direction<0)direction=0; // snap down to the preset below
    return render_scale_presets[std::clamp(index+direction,0,presets-1)];
}
class MenuModel {
    bool world_features_;
    bool studio_controls_;
    bool narrator_;
    int trophy_count_;
    bool mobile_; // Android: no window rows or texture folders; GPU driver rows
    bool opened_=false;
    MenuPage page_=MenuPage::settings;
    MenuTab tab_=MenuTab::general;
    int mod_rows_=1;
    int selection_=0;
    bool tabs_focused_=false;
    inline static constexpr SettingsRow general_rows_[]={row_volume,row_frame_lock,row_performance_overlay,row_offline,row_narrator,row_narrator_volume};
    inline static constexpr SettingsRow display_rows_[]={row_display_mode,row_window_size,row_aspect_ratio,row_render_scale,row_upscaler,row_sharpness};
    inline static constexpr SettingsRow graphics_rows_[]={row_texture_replace,row_texture_dump,row_texture_auto,row_studio_profile,row_studio_reflections,row_studio_bloom,row_studio_audience};
    inline static constexpr SettingsRow mobile_display_rows_[]={row_render_scale,row_upscaler,row_sharpness};
    inline static constexpr SettingsRow mobile_graphics_rows_[]={row_gpu_driver,row_gpu_install,row_gpu_remove,row_studio_reflections,row_studio_bloom,row_studio_audience};
public:
    explicit MenuModel(bool studio_controls,int trophy_count=0,bool mobile=false,bool narrator=false,bool world_features=true)
        :world_features_(world_features),studio_controls_(world_features && studio_controls),narrator_(world_features && narrator && !mobile),trophy_count_(world_features?trophy_count:0),mobile_(mobile) {}
    bool mobile()const{return mobile_;}
    bool open()const{return opened_;}
    MenuPage page()const{return page_;}
    MenuTab tab()const{return tab_;}
    bool root()const{return page_==MenuPage::settings||page_==MenuPage::controllers||page_==MenuPage::phones||page_==MenuPage::mods||page_==MenuPage::trophies;}
    bool tabs_focused()const{return tabs_focused_;}
    void focus_tabs(){tabs_focused_=true;}
    void enter_options(){tabs_focused_=false;selection_=0;}
    void set_tab(MenuTab tab){
        tab_=tab;page_=tab==MenuTab::controllers?MenuPage::controllers:tab==MenuTab::phones?MenuPage::phones:
            tab==MenuTab::mods?MenuPage::mods:tab==MenuTab::trophies?MenuPage::trophies:MenuPage::settings;
        selection_=0;tabs_focused_=true;
    }
    bool world_features()const{return world_features_;}
    int tab_count()const{return !world_features_?int(MenuTab::mods):trophy_count_?int(MenuTab::count):int(MenuTab::trophies);}
    void cycle_tab(int direction){
        set_tab(MenuTab((int(tab_)+direction+tab_count())%tab_count()));
    }
    int selection()const{return selection_;}
    void set_mod_rows(int rows){mod_rows_=rows;}
    int option_rows()const{
        if(!world_features_){
            if(page_==MenuPage::controllers)return 3;
            if(page_==MenuPage::settings)return tab_==MenuTab::display?5:3;
        }
        if(page_==MenuPage::narrator_confirm)return 2;
        if(page_==MenuPage::mods)return mod_rows_;
        if(page_==MenuPage::settings)return tab_==MenuTab::display?(mobile_?3:6):tab_==MenuTab::graphics?(studio_controls_?(mobile_?6:7):3):(narrator_?6:4);
        if(page_==MenuPage::trophies)return trophy_count_;
        // Mobile: Controls adds the on-screen buzzer row, Quit adds Restart.
        return page_==MenuPage::controllers?(mobile_?5:4):page_==MenuPage::phones?6:
            page_==MenuPage::bindings?8:
            page_==MenuPage::controller_options?4:page_==MenuPage::phone_seats?9:3;
    }
    int rows()const{return option_rows()+(root()?3:0);}
    // Stable setting/action IDs are separate from the short visible row index.
    int setting_row(int row)const{
        if(row<0||row>=rows())return -1;
        if(root()&&row>=option_rows())return row_save+(row-option_rows());
        if(page_!=MenuPage::settings)return -1;
        if(row<0||row>=option_rows())return -1;
        if(!world_features_ && tab_==MenuTab::display && row>=2)++row; // no game camera patches
        if(mobile_)return tab_==MenuTab::display?mobile_display_rows_[row]:tab_==MenuTab::graphics?mobile_graphics_rows_[row]:general_rows_[row];
        return tab_==MenuTab::display?display_rows_[row]:tab_==MenuTab::graphics?graphics_rows_[row]:general_rows_[row];
    }
    void select(int row){selection_=std::clamp(row,0,rows()-1);tabs_focused_=false;}
    void select_setting(SettingsRow setting){
        for(int tab=0;tab<tab_count();++tab){
            set_tab(MenuTab(tab));
            for(int row=0;row<rows();++row)if(setting_row(row)==setting){select(row);return;}
        }
        set_tab(MenuTab::general);
    }
    void show(MenuPage page){
        if(page==MenuPage::settings){set_tab(MenuTab::general);enter_options();return;}
        if(page==MenuPage::controllers)tab_=MenuTab::controllers;
        if(page==MenuPage::phones)tab_=MenuTab::phones;
        page_=page;selection_=0;tabs_focused_=false;
    }
    void back(){
        if(root()){focus_tabs();return;}
        if(page_==MenuPage::bindings||page_==MenuPage::controller_options)set_tab(MenuTab::controllers);
        else if(page_==MenuPage::phone_seats)set_tab(MenuTab::phones);
        else set_tab(tab_);
        enter_options();
    }
    void close(){opened_=false;set_tab(MenuTab::general);}
    void navigate(MenuAction a){
        if(a==MenuAction::toggle){if(opened_)close();else {opened_=true;set_tab(MenuTab::general);}return;}
        if(!opened_)return;
        if(a==MenuAction::back){if(root()&&tabs_focused_)close();else back();return;}
        if(tabs_focused_){
            if(a==MenuAction::left)cycle_tab(-1);
            if(a==MenuAction::right)cycle_tab(1);
            if(a==MenuAction::accept||a==MenuAction::down){set_tab(tab_);enter_options();}
            if(a==MenuAction::up){tabs_focused_=false;selection_=rows()-1;}
            return;
        }
        if(a==MenuAction::up){if(selection_==0)focus_tabs();else --selection_;}
        if(a==MenuAction::down){if(selection_==rows()-1)focus_tabs();else ++selection_;}
    }
};
}

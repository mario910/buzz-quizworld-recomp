#pragma once
#include "framework/input/router.h"

#ifdef BUZZ_REVIVAL
#include <chrono>
namespace buzz_input {
// An online character picker can veto red for one handset. The USB
// worker never reads guest memory. Expire the veto if the lobby disappears.
inline std::atomic<uint64_t> character_guard{};
inline uint64_t guard_time() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline void guard_characters(unsigned players) {
    character_guard.store(players ? ((guard_time()+200)<<8)|(players&255) : 0,
                          std::memory_order_relaxed);
}
inline uint64_t filter_characters(uint64_t state) {
    auto guard=character_guard.load(std::memory_order_relaxed);
    if(guard && (guard>>8)>guard_time())
        for(unsigned i=0;i<max_players;++i)
            if(guard&(1u<<i))state&=~bits(i,1);
    return state;
}
}
#endif

void buzz_input_init();
void buzz_input_key(uint32_t key,int down);
uint64_t buzz_input_poll(uint64_t scripted_pulses);
unsigned buzz_input_players();
// Host PC-menu controls. Capture flushes retained taps and suppresses gameplay
// input until release. Reconfiguration is transactional; receiver count is fixed
// for this run (changing 4/8 players requires USB reinitialization/restart).
void buzz_input_capture(bool open);
bool buzz_input_reconfigure(const std::string& ini,std::string& error);
buzz_input::Config buzz_input_current_config();
bool buzz_input_take_menu_request();
void buzz_input_enable_menu(bool enabled);
uint16_t buzz_input_host_pad_buttons(unsigned slot); // focused host input, not guest input
// What is connected in a gamepad slot, for on-screen button symbols.
enum class PadKind : unsigned { none, xbox, playstation };
PadKind buzz_input_pad_kind(unsigned slot);
bool buzz_input_host_pad_connected(unsigned slot);
bool buzz_input_format_config(const buzz_input::Config&,std::string& ini,std::string& error);
// Automatic player slots. Keyboard key sets, AUTO pads and phones are equal
// devices: none has a player until it joins on the game's player-join screen
// (see JoinWatch); its press there takes the first free player and joins it.
// Outside that screen an unjoined keyboard set or pad drives P1 for the menus
// (unless a joined device holds P1); unjoined phones stay idle. When the
// screen closes, places that did not join in the game are released. A player
// the game has joined but no device holds any more (a phone that left) is
// taken over by the next device or phone that presses, even mid-game.
bool buzz_input_reserve_phone_slot(unsigned player,bool restoring);
void buzz_input_set_phone_slots(uint32_t mask); // slots reserved by phones
int buzz_input_pad_auto_player(unsigned slot); // auto pad's current player, or -1
void buzz_input_lights(unsigned receiver,uint8_t handsets); // guest light report, bit per handset
bool buzz_input_join_open();                   // player screen showing, or an orphaned player to take over
// Called (outside input locks) with phone slots to release: when the player
// screen closes, places that did not join; when it opens, saved places whose
// phones have yet to resume since hosting started.
void buzz_input_set_phone_release(void (*release)(uint32_t mask,bool restored_only));
// Host HID receivers are independent sources, not guest USB devices. Receiver
// slots map to P1-P4/P5-P8; the second requires the existing eight-player mode.
void buzz_input_physical_state(unsigned receiver,uint32_t buttons,bool connected);
bool buzz_input_physical_connected(unsigned receiver);
#ifndef _WIN32
bool buzz_input_receivers_ready();
#ifdef __ANDROID__
void buzz_input_usb_host(bool available);
void buzz_input_usb_visibility(bool visible);
#endif
#endif
uint8_t buzz_input_host_physical_buttons(); // OR of handsets, focused menu navigation only
// Windows RawInput DualShock 4 / DualSense pads (adapter index 0..3), as
// XInput-style button bits. They share the four gamepad slots with XInput.
void buzz_input_hid_pad(unsigned index,uint16_t buttons,bool connected);
// Independent remote source per player; expiry/kick drops retained pulses too.
void buzz_input_remote(unsigned player,uint8_t held,uint8_t pressed,bool disconnected);
void buzz_input_touch(unsigned player,uint8_t held,bool cancel);

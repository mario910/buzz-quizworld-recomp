#pragma once
// Platform-independent input contract. Providers never know about USB/guest RAM.
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string>

namespace buzz_input {
constexpr unsigned max_players=8, button_count=5, provider_count=17;
constexpr uint64_t valid_mask=(uint64_t{1}<<40)-1;
enum Button : unsigned { red, yellow, green, orange, blue };
enum Provider : unsigned { keyboard=0, gamepad0=1, script=5, remote0=6, physical0=14, touchscreen=16 };
constexpr uint64_t bits(unsigned player, uint8_t buttons) {
    return player<max_players ? uint64_t(buttons&31u)<<(player*5) : 0;
}
constexpr uint32_t receiver_bits(uint64_t state,unsigned receiver) {
    return receiver<2 ? uint32_t((state>>(receiver*20))&0xfffffu) : 0;
}

// The startup card owns input until the first red press is released.
// This runs before the title polls either USB receiver.
struct StartupCard {
    std::atomic<bool> visible{false};
    uint64_t blocked=0; // buzzer worker only
    uint64_t filter(uint64_t state){
        blocked&=state;
        if(!visible.load())return state&~blocked;
        blocked=state;
        constexpr uint64_t redMask=valid_mask/31;
        if(state&redMask)visible=false;
        return 0;
    }
};
inline StartupCard startup_card;

// Serialized by the host adapter. Independent providers cannot release each
// other's buttons. Rising edges survive a short down/up between USB polls.
class Router {
    struct Source { uint64_t held=0; std::array<uint64_t,40> until{}; };
    std::array<Source,provider_count> sources{};
    unsigned pulse_ms;
public:
    explicit Router(unsigned pulse=80):pulse_ms(pulse){}
    void set_pulse(unsigned pulse){pulse_ms=pulse;}
    void pulse(unsigned source,uint64_t mask,uint64_t now) {
        if(source>=sources.size())return;
        auto& s=sources[source];
        const uint64_t end=now>UINT64_MAX-pulse_ms ? UINT64_MAX : now+pulse_ms;
        for(unsigned i=0;i<40;++i)if(mask&(uint64_t{1}<<i))
            if(s.until[i]<end)s.until[i]=end;
    }
    void state(unsigned source,uint64_t mask,uint64_t now) {
        if(source>=sources.size())return;
        mask&=valid_mask;
        pulse(source,mask&~sources[source].held,now);
        sources[source].held=mask;
    }
    void release(unsigned source,bool discard_pulses=false) {
        if(source>=sources.size())return;
        sources[source].held=0;
        if(discard_pulses)sources[source].until.fill(0);
    }
    uint64_t sample(uint64_t now) const {
        uint64_t result=0;
        for(const auto& s:sources){
            result|=s.held;
            for(unsigned i=0;i<40;++i)if(s.until[i]>now)result|=uint64_t{1}<<i;
        }
        return result&valid_mask;
    }
};

// The game's player-join screen, read from the handset lights it sends to one
// receiver: they blink between "all four on" and "only the joined players".
// Require two returns to all-on from the same partial mask. A single flash
// also occurs during gameplay. Once open, each cycle can update the joined set.
// shortcut: identical gameplay blinks are ambiguous, use guest screen state if a mode shares this pattern.
class JoinWatch {
    uint8_t state_=15, candidate_=0, joined_=0;
    uint64_t changed_at_=0;
    std::optional<uint64_t> returned_at_, confirmed_at_;
public:
    static constexpr uint64_t window_ms=2000;
    void lights(uint8_t four,uint64_t now) {
        four&=15;
        if(four==state_)return;
        if(four==15&&now-changed_at_<=window_ms){
            if(open(now)||(recent_return(now)&&candidate_==state_)){
                joined_=state_;
                confirmed_at_=now;
            }
            candidate_=state_;
            returned_at_=now;
        }
        state_=four;
        changed_at_=now;
    }
    bool open(uint64_t now) const {return confirmed_at_&&now-*confirmed_at_<=window_ms;}
    bool recent_return(uint64_t now) const {return returned_at_&&now>=*returned_at_&&now-*returned_at_<=window_ms;}
    uint8_t joined() const {return joined_;} // last confirmed joined handsets (bits 0-3)
    // At close: when the last free handset joins, the blinking stops with every
    // light steady on, so the lights the game leaves on also count as joined.
    uint8_t settled(uint64_t opened_at) const {
        // The other receiver may confirm the screen after this one filled.
        // An initial or stale all-on state alone is not evidence of a full bank.
        const bool filled_early=state_==15&&recent_return(opened_at);
        return confirmed_at_||changed_at_>=opened_at||filled_early ? uint8_t(joined_|state_) : 0;
    }
};
struct Config {
    // Eight player slots by default; four remains available (restart).
    unsigned players=8, pulse_ms=250;
    // Gamepad support is always on. Older files may still carry gamepads=0/1;
    // the parser accepts and ignores it.
    bool background_gamepads=false;
    std::array<std::array<unsigned,5>,8> keys{};
    // One button layout shared by every gamepad (saved as "gamepad="). Pads
    // have no fixed player: each joins on the game's player screen.
    std::array<uint16_t,5> pad_buttons{};
};
Config defaults();
// Strict, transactional parser: unknown/duplicate entries and invalid mappings
// are errors; no partially applied configuration escapes on failure.
// Older files with per-slot "gamepad.N=player,buttons" lines still load: the
// lowest slot's buttons become the shared layout and the players are dropped.
// A layout equal to an earlier default becomes the current default.
bool parse_config(const std::string& text,Config& config,std::string& error);
bool parse_keys(const std::string& text,std::array<unsigned,5>& keys);
uint8_t map_pad(uint16_t buttons,const std::array<uint16_t,5>& mapping);
// Earlier defaults (START,Y,A,B,X; RB,LEFT,DOWN,RIGHT,UP; LB,A,B,X,Y). A saved
// mapping equal to one of them was never customised: parse_config replaces it
// with the current default. Any other mapping is kept as the user's choice.
bool is_previous_default_pad_mapping(const std::array<uint16_t,5>& mapping);
const char* pad_button_name(uint16_t button);
// Host slot for a non-XInput pad (DualShock 4 / DualSense via RawInput): the
// lowest of the four slots not occupied by an XInput pad or another such pad,
// like SDL's player index. -1 if all four are taken.
constexpr int pick_pad_slot(uint8_t occupied) {
    for(int slot=0;slot<4;++slot)if(!((occupied>>slot)&1))return slot;
    return -1;
}
}

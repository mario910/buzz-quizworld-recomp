#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>

namespace buzz_phone {
// Pure session state. The server serializes calls; time is monotonic milliseconds.
// Only accepted, strictly increasing packets can produce an input edge.
constexpr uint64_t input_lease_ms=1200;
// join(): take the first player slot no phone and no local controller holds.
constexpr unsigned auto_slot=255;
struct Player {
    std::string resume, control, name;
    uint64_t sequence=0,last_seen=0;
    uint8_t held=0;
    bool online=false;
    bool needs_neutral=false;
    std::string attempt; // transient retry credential, never saved to the pairing file
    bool awaiting_input=false;
};
struct Join {int status=200;unsigned player=0;std::string resume,control,error;};
class Sessions {
    std::function<std::string()> token_;
    std::function<void(unsigned,uint8_t,uint8_t,bool)> input_;
    std::function<bool(unsigned,bool)> reserve_;
    std::function<bool()> open_;
public:
    unsigned count;
    bool locked=false;
    std::string room; // pairing-file generation only; joining no longer needs it
    std::array<Player,8> players{};
    Sessions(unsigned count,std::function<std::string()> token,
             std::function<void(unsigned,uint8_t,uint8_t,bool)> input);
    // Atomically reserve a place against local inputs. The second argument is
    // true when loading an existing pairing before the player screen opens.
    void set_reserve(std::function<bool(unsigned,bool)> reserve){reserve_=std::move(reserve);}
    // When set, new joins wait (425) until joining or replacement is possible.
    void set_join_open(std::function<bool()> open){open_=std::move(open);}
    // Open joining: no pairing key is needed (lock() still stops new players).
    Join join(const std::string& resume,unsigned slot,const std::string& name,uint64_t now,
              const std::string& attempt={});
    // 200 includes duplicates (idempotent acknowledgement), 409 is an old packet.
    int update(const std::string& control,uint64_t sequence,unsigned held,unsigned pressed,uint64_t now);
    bool leave(const std::string& control,const std::string& attempt={});
    void kick(unsigned slot);
    uint32_t release_slots(uint32_t mask,bool restored_only);
    void reset();
    void expire(uint64_t now);
    uint32_t reserved_mask() const;
    // Pairing that survives a restart: the room secret and each player's slot,
    // name and resume credential (never control credentials or input state).
    std::string save() const;
    bool restore(const std::string& text); // false (unchanged) when invalid
};
}

#pragma once
#include <atomic>
#include <string>

namespace buzz_feedback {
// Single-producer hints. Concurrent actions in the same frame share a cue.
enum class Cue { none, penalty, transfer, jackpot, tile, solved };
inline std::atomic<Cue> next{Cue::none};
inline void notify(const std::string& event) {
    if (event=="penalty") next.store(Cue::penalty);
    else if (event=="steal") next.store(Cue::transfer);
    else if (event=="pot") next.store(Cue::jackpot);
    else if (event=="tile") next.store(Cue::tile);
    else if (event=="solved") next.store(Cue::solved);
}
}

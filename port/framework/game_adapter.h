#pragma once
#include "ppu_recomp.h"

extern "C" void ps3_hle_register_ctx(uint32_t, const char*, void (*)(ppu_context*));
extern "C" void buzz_edge_stats(unsigned*, unsigned long long*);
void buzz_register_virtual_buzzer();
void buzz_register_video_queue();
bool buzz_edge_inflate(ppu_context*);
bool buzz_video_queue_push(ppu_context*);

namespace buzz::adapter {
// Bind the title-specific failure policy at compile time. The handlers above
// are linked from the selected profile, including regenerated disc bindings.
template<void (*Unhandled)(ppu_context*)>
inline void push(ppu_context* ctx) {
    if (!buzz_edge_inflate(ctx) && !buzz_video_queue_push(ctx))
        Unhandled(ctx);
}

template<void (*Unhandled)(ppu_context*)>
inline void register_media(const char* label) {
    buzz_register_video_queue();
    ps3_hle_register_ctx(0x8A85674Du, label, push<Unhandled>);
}
}

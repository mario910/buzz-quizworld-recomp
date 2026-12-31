#pragma once
#include "../pc_runtime.h"
#include "../pc_overlay.h"

extern "C" void buzz_register_frame_limit(void);

namespace buzz::desktop {
// The game adapter registers the receiver before starting these services.
// Its input configuration determines the available slots.
inline void start() {
    buzz_phone::host().set_occupancy(buzz_input_reserve_phone_slot,buzz_input_set_phone_slots,buzz_input_join_open);
    buzz_input_set_phone_release([](uint32_t mask,bool restored_only){
        buzz_phone::host().release_slots(mask,restored_only);
    });
    buzz_pc_phone_initialize(buzz_input_players(),buzz_input_remote);
    buzz_register_frame_limit();
    buzz_pc_overlay_register();
}
}

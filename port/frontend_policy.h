#pragma once
#include <cstdint>
struct ppu_context;
enum class BuzzFrontendInclude {
    none, buzzer_test, menu, rounds, questions, registration, pie, eliminator,
    // Internal Lua calls handled by the port, with no disk access.
    consumed, one_result, two_results, round_support, frontend
};
void buzz_register_frontend_policy();
bool buzz_frontend_needs_include();
BuzzFrontendInclude buzz_frontend_target_include(uint32_t lua_state);
void buzz_frontend_apply_policy(ppu_context*, uint32_t lua_state, BuzzFrontendInclude);

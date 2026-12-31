#pragma once
#include <cstdint>
struct ppu_context;
enum class BuzzFrontendInclude {
    none, buzzer_test, menu, rounds, questions, registration, pie, eliminator,
    // Internal Lua calls handled by the port, with no disk access.
    consumed, one_result, two_results, round_packages, remember, recall, disc, caption, builtin, scene, audio, reaction, round_support, frontend, home
#ifdef BUZZ_REVIVAL
    , sofa, social
#endif
};
bool buzz_frontend_route_call(ppu_context*, uint32_t lua_state, BuzzFrontendInclude);
void buzz_frontend_resolve_round_resource(ppu_context*, void (*resolve)(ppu_context*));
void buzz_register_frontend_policy();
bool buzz_frontend_needs_include();
BuzzFrontendInclude buzz_frontend_target_include(uint32_t lua_state);
void buzz_frontend_apply_policy(ppu_context*, uint32_t lua_state, BuzzFrontendInclude);

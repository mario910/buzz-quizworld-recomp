#pragma once
#include <atomic>
#include <cstdlib>
#include <cstring>

namespace buzz {
inline std::atomic<unsigned> studio_players{0};
// The frontend thread enters menu setup before the renderer starts its
// expensive first frame. The desktop HUD can still draw at this point.
inline std::atomic<bool> studio_menu_requested{false};
enum StudioEffect : unsigned { floor_reflections = 1, bloom = 2, audience_lighting = 4 };
inline constexpr unsigned all_studio_effects = floor_reflections | bloom | audience_lighting;
inline constexpr unsigned simple_reflections = 8; // Modifier of floor_reflections.
enum class StudioProfile : unsigned { automatic, performance, balanced, quality };
inline const char* profile_name(StudioProfile profile)
{
    switch (profile) {
    case StudioProfile::automatic: return "auto";
    case StudioProfile::performance: return "performance";
    case StudioProfile::balanced: return "balanced";
    case StudioProfile::quality: return "quality";
    }
    return "";
}
inline unsigned profile_effects(StudioProfile profile)
{
    if (profile == StudioProfile::performance) return floor_reflections | simple_reflections;
    if (profile == StudioProfile::balanced) return floor_reflections | simple_reflections | bloom;
    return all_studio_effects;
}
inline bool valid_studio_effects(unsigned mask)
{
    return mask <= (all_studio_effects | simple_reflections) &&
           (!(mask & simple_reflections) || (mask & floor_reflections));
}

inline unsigned default_studio_effects()
{
    static const unsigned defaults = []() -> unsigned {
        const char* mode = std::getenv("BUZZ_STUDIO_DETAIL");
        if (!mode || !*mode || std::strcmp(mode, "balanced") == 0) return 0;
        if (std::strcmp(mode, "effects") == 0) return audience_lighting;
        return all_studio_effects;
    }();
    return defaults;
}

// Render dispatch and the PC settings overlay can run on different threads.
inline std::atomic<unsigned>& active_studio_effects()
{
    static std::atomic<unsigned> effects{default_studio_effects()};
    return effects;
}
inline bool studio_effect_enabled(StudioEffect effect)
{
    return (active_studio_effects().load(std::memory_order_relaxed) & effect) != 0;
}
inline std::atomic<StudioProfile> automatic_choice{StudioProfile::quality};
inline unsigned selected_effects(StudioProfile profile)
{
    if (profile != StudioProfile::automatic) return profile_effects(profile);
#ifdef __ANDROID__
    return default_studio_effects();
#else
    // Keep explicit full/original and audience-only environment overrides.
    if (default_studio_effects()) return default_studio_effects();
    return profile_effects(automatic_choice.load());
#endif
}
}

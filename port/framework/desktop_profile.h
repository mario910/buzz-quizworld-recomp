#pragma once
#include <filesystem>

namespace buzz_pc {
// The working directory is part of the existing Quiz World install layout.
// Keep it stable even when both games are launched from the same directory.
#ifdef BUZZ_QUIZTV_DESKTOP
inline constexpr bool world_features = false;
inline std::filesystem::path profile_directory() { return std::filesystem::current_path() / "quiztv"; }
#else
inline constexpr bool world_features = true;
inline std::filesystem::path profile_directory() { return std::filesystem::current_path(); }
#endif
}

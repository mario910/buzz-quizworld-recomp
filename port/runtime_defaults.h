#pragma once
// Call before caching geometry options during static initialization.
// On Mach-O the order of constructors across object files can vary.
#if defined(__APPLE__) && defined(BUZZ_STANDALONE)
void buzz_ensure_runtime_defaults();
#else
inline void buzz_ensure_runtime_defaults() {}
#endif

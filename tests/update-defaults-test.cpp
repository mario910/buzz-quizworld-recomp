#include <cstdlib>
#include <cstring>

static bool matches(const char* key, const char* expected) {
    const char* value = std::getenv(key);
    return value && std::strcmp(value, expected) == 0;
}

int main() {
    // The launcher can override a common setting. Never import disc job
    // switches into 1.02, which selects its own native completion adapter.
    return matches("PS3RECOMP_VK_PRESENT_MODE", "mailbox") &&
           matches("SPURS_JTS_WAKE", "1") &&
           matches("SPURS_POOL_SEQUENCE", "0") &&
           matches("BUZZ_NATIVE_COMPLETION", "2") &&
           !std::getenv("BUZZ_GEOMETRY_JOB") ? 0 : 1;
}

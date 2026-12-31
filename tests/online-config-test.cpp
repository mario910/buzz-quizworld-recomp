#include "../port/online_config.h"
#include <iostream>

int main() {
    using namespace buzz_revival;
    for (const char* invalid : {"", "0.0.0.0", "224.1.1.1", "1.2.3", "1.2.3.4.",
                                "1.2.333.4", "1.2.3.4:5", "1.2.03.4", "1.2.3.4 "})
        if (parse(invalid)) return 1;
    const Address expected{192,0,2,42};
    if (parse("192.0.2.42") != expected) return 2;
#ifdef _WIN32
    _putenv_s("BUZZ_ONLINE_DISABLED", "");
    _putenv_s("BUZZ_REVIVAL_IPV4", "192.0.2.42");
    _putenv_s("BUZZ_RPCN_PIPE", "4,5");
#else
    unsetenv("BUZZ_ONLINE_DISABLED");
    setenv("BUZZ_REVIVAL_IPV4", "192.0.2.42", 1);
    setenv("BUZZ_RPCN_PIPE", "4,5", 1);
#endif
#ifdef BUZZ_REVIVAL
    if (!attached() || endpoint() != expected) return 3;
#else
    if (attached() || endpoint()) return 4;
#endif
#ifdef _WIN32
    _putenv_s("BUZZ_ONLINE_DISABLED", "1");
#else
    setenv("BUZZ_ONLINE_DISABLED", "1", 1);
#endif
    return attached() || endpoint() ? 5 : 0;
}

#pragma once
#include "mod_strings.h"
#include <cstdlib>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

namespace buzz_pc {
inline const buzz_mod_ui::Strings& modStrings() {
    static const auto& ui = []() -> const buzz_mod_ui::Strings& {
        for (auto key : {"BUZZ_MOD_LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
            const char* code = std::getenv(key);
            if (code && *code) return buzz_mod_ui::strings(code);
        }
#ifdef _WIN32
        wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
        if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name,
                             LOCALE_NAME_MAX_LENGTH, 0)) {
            std::string code;
            for (auto p = name; *p; ++p) code += char(*p);
            return buzz_mod_ui::strings(code);
        }
#endif
        return buzz_mod_ui::strings("en");
    }();
    return ui;
}
}

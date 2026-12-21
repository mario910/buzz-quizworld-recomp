// The UI font for the in-game PC menu: the platform's
// regular sans-serif face, or nullptr to keep ImGui's built-in font.
#pragma once
#include <filesystem>
#include <string_view>
#include <system_error>

inline const char* buzz_system_ui_font()
{
#ifdef _WIN32
    static const char* const candidates[]={"C:/Windows/Fonts/segoeui.ttf"};
#elif defined(__ANDROID__)
    // Static Roboto first: newer releases ship Roboto-Regular as a variable font.
    static const char* const candidates[]={
        "/system/fonts/RobotoStatic-Regular.ttf",
        "/system/fonts/Roboto-Regular.ttf",
        "/system/fonts/DroidSans.ttf",
    };
#else
    // Debian/Ubuntu, Arch/SteamOS, Fedora, then DejaVu and GNOME defaults.
    static const char* const candidates[]={
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/Adwaita/AdwaitaSans-Regular.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    };
#endif
    for (const char* path : candidates) {
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error)) return path;
    }
    return nullptr;
}

// Merge a CJK face only for menus that need one.
inline const char* buzz_script_font(std::string_view code) {
    if(code!="ja" && code!="ko" && code!="zh")return nullptr;
#ifdef _WIN32
    const char* path=code=="ja"?"C:/Windows/Fonts/YuGothM.ttc":
                     code=="ko"?"C:/Windows/Fonts/malgun.ttf":"C:/Windows/Fonts/msyh.ttc";
#elif defined(__APPLE__)
    const char* path=code=="ja"?"/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc":
                     code=="ko"?"/System/Library/Fonts/AppleSDGothicNeo.ttc":"/System/Library/Fonts/PingFang.ttc";
#elif defined(__ANDROID__)
    const char* path="/system/fonts/NotoSansCJK-Regular.ttc";
#else
    const char* path="/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc";
#endif
    std::error_code ec;
    return std::filesystem::is_regular_file(path,ec)?path:nullptr;
}

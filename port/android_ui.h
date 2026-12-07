#pragma once
// Android settings that live in the Java shell (BuzzActivity), reached from
// the in-game menu. Every call is cheap enough for a menu frame except
// gpu_drivers(), which the menu caches and refreshes on revision changes.
#include <string>
#include <vector>

namespace buzz_android_ui {
struct GpuDriver { std::string id, label; }; // id "" is the system driver
struct GpuDrivers {
    std::vector<GpuDriver> installed;   // system driver first
    std::string selected;               // used from the next start
    std::string active;                 // loaded by this process
};
// Display density in dp per pixel (1 on a 160 dpi screen).
float density();
GpuDrivers gpu_drivers();
// Increments whenever the driver list or selection changes (an import finishes).
int revision();
void select_gpu_driver(const std::string& id);
void install_gpu_driver();   // opens the system file picker
// Refused for the driver this process uses; the selection falls back to the system driver.
bool remove_gpu_driver(const std::string& id);
void restart_game();
// On-screen buzzers: 0 hide when unused, 1 always shown, 2 off.
enum TouchMode { touch_auto = 0, touch_always = 1, touch_off = 2 };
int touch_mode();
void set_touch_mode(int mode);
// The Java controls step aside while the settings menu is open.
void menu_visible(bool open);
}

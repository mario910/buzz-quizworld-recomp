#pragma once
void buzz_pc_overlay_register();

#ifdef __APPLE__
struct ps3_host_overlay_frame;
bool buzz_mac_overlay_visible();
#ifdef BUZZ_REVIVAL
void buzz_mac_overlay_text(unsigned unit);
#endif
void buzz_mac_overlay_key(unsigned key, bool repeat);
void buzz_mac_overlay_pointer(float x, float y, int button = -1, bool down = false);
void buzz_mac_overlay_focus_lost();
void buzz_mac_overlay_request_quit();
bool buzz_mac_overlay_init(const ps3_host_overlay_frame&);
void buzz_mac_overlay_shutdown();
void buzz_mac_overlay_render(const ps3_host_overlay_frame&, void (*build_ui)(const ps3_host_overlay_frame&));
#endif

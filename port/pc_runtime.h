#pragma once
#include "pc_settings.h"
#include "buzzer_input.h"
#include "phone_server.h"

// Called before guest/worker initialization. Runtime settings are read once;
// normal play never polls a settings file. UI calls the API directly later.
bool buzz_pc_runtime_init();
// Called once after the input configuration determines the receiver count.
void buzz_pc_phone_initialize(unsigned players,buzz_phone::Server::Input input);
buzz_pc::Preferences buzz_pc_requested_preferences();
// The internal resolution this run renders at (fixed at startup).
unsigned buzz_pc_active_render_scale();
// The picture aspect this run renders at (fixed at startup).
buzz_pc::AspectRatio buzz_pc_active_aspect_ratio();
bool buzz_pc_performance_overlay_enabled();
bool buzz_pc_button_hints_enabled(); // live "button_hints" preference, lock-free
buzz_pc::Change buzz_pc_apply_preferences(const buzz_pc::Preferences&,bool persist);
bool buzz_pc_save_input_preferences(const buzz_input::Config&,std::string& error);

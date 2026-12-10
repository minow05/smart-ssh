#pragma once

#include "vault_client.hpp"

#include <cstdint>
#include <functional>
#include <string>

namespace smart_ssh::daemon {

struct active_window_info {
    std::string process_name;
    std::string window_title;
    std::string app_id;
    std::uintptr_t native_handle{0};
};

// Pure normalization helper (testable cross-platform)
std::string normalize_app_id(const std::string& process_name, const std::string& window_title);

// Capture the currently focused OS window and compute its normalized app_id
active_window_info capture_active_window();

// Show a minimal OS-native masked Master Password prompt (returns false if cancelled)
bool prompt_master_password_secure(const std::string& app_id, scoped_secret& out_password);

// Directly inject keystrokes into target_window without touching the OS clipboard
bool autotype_secret(const std::string& secret, const active_window_info& target_window);

// Register global hotkey (Ctrl+Shift+L) and invoke on_trigger whenever pressed
int run_global_hotkey_loop(const std::function<void()>& on_trigger);

} // namespace smart_ssh::daemon

#pragma once

#include <string>

namespace smart_ssh::daemon {

// Run persistent background hotkey listener (`smartssh-setup --daemon`)
int run_password_daemon();

// Execute a single ephemeral pull & auto-type (`smartssh-setup --pull [app_id]`)
int run_single_pull(const std::string& explicit_app_id = "");

// Push local encrypted failsafe mirror back to RPi when connection is live (`smartssh-setup --sync`)
int run_live_sync();

} // namespace smart_ssh::daemon

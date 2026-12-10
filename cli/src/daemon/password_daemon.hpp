#pragma once

namespace smart_ssh::daemon {

// Entrypoint for the background hotkey & auto-type daemon (`smartssh-setup --daemon`)
int run_password_daemon();

} // namespace smart_ssh::daemon

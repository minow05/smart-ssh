#include "password_daemon.hpp"
#include "platform_autotype.hpp"
#include "vault_client.hpp"

#include "core/configuration.hpp"
#include "utils/terminal.hpp"

#include <iostream>

namespace smart_ssh::daemon {

namespace {

bool load_configured_host(core::app_config_data& out_data) {
    core::configuration cfg;
    if (!cfg.load() || !cfg.is_configured()) {
        std::cerr << "[smart-ssh daemon] Host is not configured. Run 'smartssh-setup' first.\n";
        return false;
    }
    out_data = cfg.get_data();
    return true;
}

bool execute_ephemeral_pull(const core::app_config_data& config, const std::string& explicit_app_id) {
    active_window_info target = capture_active_window();
    if (!explicit_app_id.empty()) {
        target.app_id = explicit_app_id;
    }

    scoped_secret master_password;
    if (!prompt_master_password_secure(target.app_id, master_password)) {
        return false;
    }

    auto pull_res = vault_client::request_get_or_create(config, target.app_id, master_password.value);
    // Zero master password immediately — no longer needed once ephemeral SSH call finishes
    utils::secure_zero(master_password.value);

    if (!pull_res.ok) {
        std::cerr << "[smart-ssh daemon] Vault unlock failed for '" << target.app_id
                  << "': " << pull_res.error_message << "\n";
        return false;
    }

    bool typed = autotype_secret(pull_res.password.value, target);
    // Zero password immediately after auto-type (scoped_secret also guarantees zeroing on return)
    utils::secure_zero(pull_res.password.value);

    if (typed) {
        std::cout << "[smart-ssh daemon] "
                  << (pull_res.created ? "Created & auto-typed" : "Auto-typed")
                  << " password for '" << target.app_id << "' (v" << pull_res.vault_version
                  << (pull_res.used_offline_fallback ? ", offline mirror" : ", ephemeral SSH")
                  << ").\n";
    } else {
        std::cerr << "[smart-ssh daemon] Failed to inject keystrokes for '" << target.app_id << "'.\n";
    }
    return typed;
}

} // namespace

int run_password_daemon() {
    core::app_config_data config;
    if (!load_configured_host(config)) {
        return 1;
    }

    return run_global_hotkey_loop([&config]() {
        (void)execute_ephemeral_pull(config, "");
    });
}

int run_single_pull(const std::string& explicit_app_id) {
    core::app_config_data config;
    if (!load_configured_host(config)) {
        return 1;
    }
    return execute_ephemeral_pull(config, explicit_app_id) ? 0 : 1;
}

int run_live_sync() {
    core::app_config_data config;
    if (!load_configured_host(config)) {
        return 1;
    }

    const auto mirror_path = vault_client::resolve_mirror_path(config);
    auto local_ver = vault_client::read_local_vault_version(mirror_path);
    if (!local_ver.has_value()) {
        std::cerr << "[smart-ssh sync] No valid local encrypted mirror found at: " << mirror_path.string() << "\n";
        return 1;
    }

    scoped_secret master_password;
    master_password.value = ui::prompt_password("Enter Master Password to sync local mirror (v" +
                                                std::to_string(*local_ver) + ") to Raspberry Pi");
    if (master_password.value.empty()) {
        std::cerr << "[smart-ssh sync] Cancelled.\n";
        return 1;
    }

    auto sync_res = vault_client::sync_mirror_to_server(config, master_password.value);
    utils::secure_zero(master_password.value);

    if (!sync_res.ok) {
        std::cerr << "[smart-ssh sync] " << sync_res.error_message << "\n";
        return 1;
    }

    std::error_code ec;
    std::filesystem::remove(mirror_path.parent_path() / ".mirror_dirty", ec);
    std::cout << "[smart-ssh sync] Synced encrypted vault v" << sync_res.synced_version << " to Raspberry Pi.\n";
    return 0;
}

} // namespace smart_ssh::daemon

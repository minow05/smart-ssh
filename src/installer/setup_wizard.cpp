#include "setup_wizard.hpp"
#include "password_manager_installer.hpp"
#include "utils/terminal.hpp"
#include "core/key_manager.hpp"
#include "core/ssh_config.hpp"
#include "core/connection_manager.hpp"
#include "modules/samba/samba_manager.hpp"
#include <iostream>

namespace smart_ssh::installer {

setup_wizard_result setup_wizard::run_interactive_wizard(const std::filesystem::path& exe_dir) {
    setup_wizard_result res;
    ui::print_header("SmartSSH 2.0 Setup & Configuration Wizard");

    std::string address = ui::prompt("Enter Raspberry Pi Address / IP");
    if (address.empty()) address = "172.30.0.1";

    std::string username = ui::prompt("Enter Username");
    if (username.empty()) username = "minow";

    res.config_data.host_alias = address;
    res.config_data.host_address = address;
    res.config_data.username = username;
    res.config_data.port = 22;

    ui::print_header("Step 1: SSH Key Authentication Setup");
    std::string key_name = "id_ed25519_" + address;
    auto ssh_dir = core::get_ssh_dir();
    auto priv_key_path = ssh_dir / key_name;
    auto pub_key_path = ssh_dir / (key_name + ".pub");

    if (std::filesystem::exists(priv_key_path)) {
        ui::print_info("Using existing SSH key pair: " + priv_key_path.string());
    } else {
        ui::print_info("Generating SSH key pair '" + priv_key_path.string() + "'...");
        (void)core::generate_key(key_name, username + "@" + address, "", "ed25519");
    }
    res.config_data.identity_file = priv_key_path.string();

    ui::print_info("Deploying public key to " + username + "@" + address + "...");
    std::string samba_pass;
    bool deployed = core::deploy_public_key(pub_key_path, username, address);
    if (!deployed) {
        ui::print_warning("Direct key deployment to " + username + "@" + address + " failed.");
        ui::print_info("This usually means user '" + username + "' does not exist yet on the Raspberry Pi.");
        if (ui::confirm("Would you like to automatically create and provision user '" + username + "' on the Raspberry Pi?", true)) {
            std::string admin = ui::prompt("Enter existing Admin Username on Raspberry Pi", "minow");
            samba_pass = ui::prompt_password("Optional password for user '" + username + "' (used for Samba network shares)");
            if (core::provision_remote_user(admin, address, 22, username, pub_key_path, samba_pass)) {
                ui::print_success("User '" + username + "' created and provisioned successfully on Raspberry Pi!");
            } else {
                ui::print_error("Failed to provision user '" + username + "' on Raspberry Pi.");
            }
        }
    } else {
        ui::print_success("SSH public key deployed successfully!");
    }

    ui::print_header("Step 2: Connection Verification");
    ui::print_info("Testing connection to " + address + ":22...");
    if (core::test_connection(address, 22)) {
        ui::print_success("Connection to Raspberry Pi verified successfully!");
    } else {
        ui::print_warning("Connection check timed out or host unreachable. Setup will continue.");
    }

    ui::print_header("Step 3: Network Storage (Samba) Drive Mounting");
    if (ui::confirm("Mount Samba network drives (Home & Shared) on this computer?", true)) {
        core::active_session smb_sess;
        smb_sess.host_alias = address;
        smb_sess.host_address = address;
        smb_sess.user = username;
        smb_sess.port = 22;

        std::string home_mnt = modules::samba::get_mounted_samba_path(smb_sess, username);
        std::string shared_mnt = modules::samba::get_mounted_samba_path(smb_sess, "shared");

        if ((home_mnt.empty() || shared_mnt.empty()) && samba_pass.empty()) {
            samba_pass = ui::prompt_password("Enter Samba password for '" + username + "' (leave empty to use OS credentials)");
        }

        home_mnt = modules::samba::mount_samba_share(smb_sess, username, samba_pass);
        if (!home_mnt.empty()) {
            ui::print_success("Home Samba drive mounted at: " + home_mnt);
        } else {
            ui::print_warning("Could not auto-mount Home Samba drive (verify Samba service or credentials).");
        }

        shared_mnt = modules::samba::mount_samba_share(smb_sess, "shared", samba_pass);
        if (!shared_mnt.empty()) {
            ui::print_success("Shared Samba drive mounted at: " + shared_mnt);
        } else {
            ui::print_warning("Could not auto-mount Shared Samba drive (verify Samba service or credentials).");
        }
    }

    ui::print_header("Step 4: Ephemeral Password Manager Module");
    if (ui::confirm("Install Password Manager (RPi Vault Service + PC Hotkey Daemon)?", true)) {
        auto pm_res = password_manager_installer::run_install(res.config_data, exe_dir);
        res.config_data.custom_settings["password_manager_enabled"] = "true";
        res.config_data.custom_settings["vault_mirror_path"] = pm_res.mirror_path;
        res.config_data.custom_settings["daemon_hotkey"] = "Ctrl+Shift+L";
        if (!pm_res.daemon_path.empty()) {
            res.config_data.custom_settings["daemon_binary"] = pm_res.daemon_path;
        }
    } else {
        res.config_data.custom_settings["password_manager_enabled"] = "false";
        ui::print_info("Password Manager skipped. PC daemon will not be installed.");
    }

    res.config_data.is_configured = true;
    res.success = true;
    return res;
}

bool setup_wizard::configure_and_bind_host(const core::app_config_data& input_data, core::configuration& app_config) {
    app_config.set_data(input_data);
    if (!app_config.save()) {
        return false;
    }

    // Also update OpenSSH ~/.ssh/config for CLI compatibility
    core::ssh_config ssh_cfg;
    (void)ssh_cfg.load();

    core::host_entry entry;
    entry.name = input_data.host_alias;
    entry.host_name = input_data.host_address;
    entry.user = input_data.username;
    entry.port = input_data.port;
    entry.identity_file = input_data.identity_file;

    ssh_cfg.add_or_update_entry(entry);
    (void)ssh_cfg.save();

    return true;
}

} // namespace smart_ssh::installer

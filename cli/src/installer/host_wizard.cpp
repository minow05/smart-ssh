#include "host_wizard.hpp"
#include "utils/terminal.hpp"
#include <iostream>

namespace smart_ssh::installer {

wizard_config run_host_wizard() {
    wizard_config cfg;

    ui::print_header("SmartSSH Interactive Host Installer Wizard");

    cfg.host_address = ui::prompt("Enter Host IP / Domain");
    cfg.host_alias = cfg.host_address;
    cfg.primary_user = ui::prompt("Enter Primary Username");

    std::string extra_user = ui::prompt("Enter Additional User to Create");
    if (!extra_user.empty()) {
        cfg.additional_users.push_back(extra_user);
    }

    cfg.enable_shared_folder = ui::confirm("Enable Global Shared Folder (/home/shared) for all users?", true);

    ui::print_header("Select Modular Services to Enable");
    cfg.features.ssh_keys = ui::confirm("Enable Passwordless SSH Key Pair Setup & Deployment?", true);
    cfg.features.samba_storage = ui::confirm("Enable Network Storage (Samba & File Manager)?", true);

    ui::print_success("Wizard configuration completed!");
    return cfg;
}

} // namespace smart_ssh::installer

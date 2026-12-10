#pragma once

#include "core/configuration.hpp"
#include <filesystem>
#include <string>

namespace smart_ssh::installer {

struct password_manager_install_result {
    bool rpi_service_installed{false};
    bool vault_ready{false};
    bool mirror_saved{false};
    bool daemon_installed{false};
    std::string mirror_path;
    std::string daemon_path;
    std::string error_message;
};

class password_manager_installer {
public:
    static std::filesystem::path get_default_mirror_path();
    static std::filesystem::path get_default_daemon_install_dir();

    // Deploy smartssh_vault_service.py + venv wrapper to the user's home on RPi
    static bool deploy_rpi_vault_service(const core::app_config_data& config,
                                         const std::filesystem::path& local_service_dir);

    // Initialize a new RPi vault (or link existing multi-device vault) and save encrypted mirror locally
    static bool initialize_or_link_remote_vault(const core::app_config_data& config,
                                                const std::filesystem::path& mirror_path,
                                                bool& out_mirror_saved);

    // Copy smartssh-pw-daemon to user install dir and register OS autostart
    static bool install_local_daemon(const std::filesystem::path& daemon_source_binary,
                                     std::string& out_installed_path);

    // Run full interactive Module 2 installation (RPi service + vault init/link + PC daemon)
    static password_manager_install_result run_install(const core::app_config_data& config,
                                                       const std::filesystem::path& exe_dir);
};

} // namespace smart_ssh::installer

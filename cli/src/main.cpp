#include "core/configuration.hpp"
#include "daemon/password_daemon.hpp"
#include "installer/setup_wizard.hpp"

#include <filesystem>
#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    if (argc > 1) {
        const std::string_view arg{argv[1]};
        if (arg == "--version" || arg == "-v") {
            std::cout << "smartssh-setup 2.0.0\n";
            return 0;
        }
        if (arg == "--help" || arg == "-h") {
            std::cout << "smart-ssh 2.0 — Setup Wizard & Ephemeral Password Daemon\n"
                      << "Usage:\n"
                      << "  smartssh-setup             Launch interactive Setup Wizard\n"
                      << "  smartssh-setup --daemon    Run background hotkey password daemon\n"
                      << "  smartssh-setup --version   Show version\n";
            return 0;
        }
        if (arg == "--daemon") {
            return smart_ssh::daemon::run_password_daemon();
        }
    }

    std::error_code ec;
    std::filesystem::path self_exe;
    if (argc > 0 && argv[0] != nullptr) {
        self_exe = std::filesystem::weakly_canonical(argv[0], ec);
    }

    auto result = smart_ssh::installer::setup_wizard::run_interactive_wizard(self_exe);
    if (!result.success) {
        std::cerr << "Setup wizard failed: " << result.error_message << "\n";
        return 1;
    }

    smart_ssh::core::configuration app_config;
    if (!smart_ssh::installer::setup_wizard::configure_and_bind_host(result.config_data, app_config)) {
        std::cerr << "Failed to configure and bind host.\n";
        return 1;
    }

    return 0;
}

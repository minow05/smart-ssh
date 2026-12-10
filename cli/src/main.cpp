#include "core/configuration.hpp"
#include "installer/setup_wizard.hpp"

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
            std::cout << "smart-ssh 2.0 — Setup Wizard (SSH, Samba, Password Manager)\n"
                      << "Usage: smartssh-setup [--version | --help]\n";
            return 0;
        }
    }

    auto result = smart_ssh::installer::setup_wizard::run_interactive_wizard();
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

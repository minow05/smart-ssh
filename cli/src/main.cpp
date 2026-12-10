#include "core/configuration.hpp"
#include "installer/setup_wizard.hpp"

#include <iostream>
#include <string_view>

namespace {

void print_usage() {
    std::cout << "smart-ssh 2.0 — Modular CLI Setup Wizard\n"
              << "Usage:\n"
              << "  smartssh-setup init               Run interactive setup wizard (SSH, RPi user, Samba, modules)\n"
              << "  smartssh-setup backup <path>      Pull encrypted vault.enc to backup path\n"
              << "  smartssh-setup recover <vault>    Offline unlock of local vault.enc.bak\n"
              << "  smartssh-setup --version          Show version\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        print_usage();
        return 0;
    }

    const std::string_view cmd{argv[1]};
    if (cmd == "--version" || cmd == "-v") {
        std::cout << "smartssh-setup 2.0.0\n";
        return 0;
    }

    if (cmd == "--help" || cmd == "-h") {
        print_usage();
        return 0;
    }

    if (cmd == "init") {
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

    std::cout << "[smartssh-setup] Command '" << cmd << "' not yet implemented.\n";
    return 0;
}

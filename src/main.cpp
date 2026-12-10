#include "core/configuration.hpp"
#include "installer/setup_wizard.hpp"
#include "modules/daemon/password_daemon.hpp"
#include "utils/terminal.hpp"

#include <filesystem>
#include <iostream>
#include <string>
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
                      << "  smartssh-setup               Launch interactive Setup Wizard\n"
                      << "  smartssh-setup --daemon      Run background hotkey daemon (Ctrl+Shift+L)\n"
                      << "  smartssh-setup --pull [app]  One-shot ephemeral pull & Auto-Type\n"
                      << "  smartssh-setup --sync        Sync local failsafe mirror back to RPi\n"
                      << "  smartssh-setup --version     Show version\n";
            return 0;
        }
        if (arg == "--daemon") {
            return smart_ssh::daemon::run_password_daemon();
        }
        if (arg == "--pull") {
            std::string explicit_app = (argc > 2 && argv[2] != nullptr) ? std::string(argv[2]) : "";
            return smart_ssh::daemon::run_single_pull(explicit_app);
        }
        if (arg == "--sync") {
            return smart_ssh::daemon::run_live_sync();
        }
    }

    smart_ssh::ui::init_terminal();

    std::error_code ec;
    std::filesystem::path self_exe;
    if (argc > 0 && argv[0] != nullptr) {
        self_exe = std::filesystem::weakly_canonical(argv[0], ec);
    }

    auto result = smart_ssh::installer::setup_wizard::run_interactive_wizard(self_exe);
    if (!result.success) {
        smart_ssh::ui::print_error("Setup wizard failed: " + result.error_message);
        smart_ssh::ui::wait_for_key("Press any key to close the window...");
        return 1;
    }

    smart_ssh::core::configuration app_config;
    if (!smart_ssh::installer::setup_wizard::configure_and_bind_host(result.config_data, app_config)) {
        smart_ssh::ui::print_error("Failed to configure and bind host.");
        smart_ssh::ui::wait_for_key("Press any key to close the window...");
        return 1;
    }

    smart_ssh::ui::print_success("SmartSSH 2.0 setup completed successfully!");
    smart_ssh::ui::wait_for_key("Press any key to finish and close the window...");
    return 0;
}

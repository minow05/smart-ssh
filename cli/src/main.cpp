#include <iostream>
#include <string_view>

namespace {

void print_usage() {
    std::cout << "smart-ssh 2.0 — Modular CLI Setup Wizard\n"
              << "Usage:\n"
              << "  smartssh-setup init               Run interactive module setup wizard\n"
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

    std::cout << "[smartssh-setup] Command '" << cmd << "' scaffolded (Phase 1).\n";
    return 0;
}

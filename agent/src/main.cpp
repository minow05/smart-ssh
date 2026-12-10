#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    if (argc > 1 && std::string_view{argv[1]} == "--version") {
        std::cout << "smartssh-pw-agent 2.0.0\n";
        return 0;
    }

    std::cout << "[smartssh-pw-agent] Background hotkey & auto-type agent scaffolded (Phase 1).\n";
    return 0;
}

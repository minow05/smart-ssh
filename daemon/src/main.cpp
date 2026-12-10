#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    if (argc > 1 && std::string_view{argv[1]} == "--version") {
        std::cout << "smartssh-pw-daemon 2.0.0\n";
        return 0;
    }

    std::cout << "[smartssh-pw-daemon] Background hotkey & auto-type daemon scaffolded (Phase 1).\n";
    return 0;
}

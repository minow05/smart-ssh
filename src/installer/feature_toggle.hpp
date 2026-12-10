#pragma once

namespace smart_ssh::installer {

struct feature_flags {
    bool ssh_keys{true};
    bool samba_storage{true};
    bool password_manager{true};
    bool docker_hosting{false};
};

} // namespace smart_ssh::installer

#include "docker_manager.hpp"

namespace smart_ssh::modules::docker {

bool docker_manager::is_remote_docker_available(const core::app_config_data& /*config*/) {
    // Skeleton: to be implemented when Docker hosting module is enabled
    return false;
}

std::vector<container_info> docker_manager::list_containers(const core::app_config_data& /*config*/) {
    // Skeleton: to be implemented when Docker hosting module is enabled
    return {};
}

bool docker_manager::configure_remote_docker_access(const core::app_config_data& /*config*/) {
    // Skeleton: to be implemented when Docker hosting module is enabled
    return false;
}

} // namespace smart_ssh::modules::docker

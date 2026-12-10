#pragma once

#include "core/configuration.hpp"
#include <string>
#include <vector>

namespace smart_ssh::modules::docker {

struct container_info {
    std::string id;
    std::string name;
    std::string status;
};

/**
 * @brief Skeleton for future RPi Docker container management module.
 */
class docker_manager {
public:
    static bool is_remote_docker_available(const core::app_config_data& config);
    static std::vector<container_info> list_containers(const core::app_config_data& config);
    static bool configure_remote_docker_access(const core::app_config_data& config);
};

} // namespace smart_ssh::modules::docker

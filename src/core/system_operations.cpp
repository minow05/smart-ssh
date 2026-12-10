#include "system_operations.hpp"
#include "utils/exec.hpp"

namespace smart_ssh::core {

namespace {

std::string build_ssh_target(const active_session& session) {
    if (!session.user.empty() && !session.host_address.empty()) {
        return session.user + "@" + session.host_address;
    }
    return session.host_alias;
}

} // namespace

std::string check_remote_disk_space(const active_session& session) {
    std::string target = build_ssh_target(session);
    std::string cmd = "ssh";
    if (session.port != 22) cmd += " -p " + std::to_string(session.port);
    if (!session.identity_file.empty()) cmd += " -i \"" + session.identity_file + "\"";
    cmd += " " + target + " \"df -h /\"";

    auto res = utils::run_command(cmd);
    return res.stdout_str;
}

std::string check_remote_quota(const active_session& session) {
    std::string target = build_ssh_target(session);
    std::string user = session.user.empty() ? "pi" : session.user;
    std::string cmd = "ssh";
    if (session.port != 22) cmd += " -p " + std::to_string(session.port);
    if (!session.identity_file.empty()) cmd += " -i \"" + session.identity_file + "\"";
    cmd += " " + target + " \"sh -c 'quota -u " + user + " 2>/dev/null || du -sh /home/" + user + " 2>/dev/null || echo Brak danych'\"";

    auto res = utils::run_command(cmd);
    return res.stdout_str;
}

} // namespace smart_ssh::core

#include "password_manager_installer.hpp"
#include "utils/exec.hpp"
#include "utils/terminal.hpp"

#include <array>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace smart_ssh::installer {

namespace {

std::string get_home_env() {
#ifdef _WIN32
    const char* val = std::getenv("USERPROFILE");
#else
    const char* val = std::getenv("HOME");
#endif
    return val ? std::string(val) : ".";
}

std::string escape_json_string(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char c : input) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

std::string extract_json_string_field(const std::string& json_str, const std::string& field_name) {
    const std::string key = "\"" + field_name + "\"";
    auto pos = json_str.find(key);
    if (pos == std::string::npos) return "";
    pos = json_str.find(':', pos + key.size());
    if (pos == std::string::npos) return "";
    pos = json_str.find('\"', pos + 1);
    if (pos == std::string::npos) return "";
    ++pos;
    std::string value;
    while (pos < json_str.size()) {
        char c = json_str[pos++];
        if (c == '\\' && pos < json_str.size()) {
            value.push_back(json_str[pos++]);
        } else if (c == '\"') {
            break;
        } else {
            value.push_back(c);
        }
    }
    return value;
}

std::vector<unsigned char> base64_decode(const std::string& encoded) {
    static constexpr std::array<int, 256> kTable = []() {
        std::array<int, 256> t{};
        t.fill(-1);
        const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) {
            t[static_cast<unsigned char>(chars[i])] = i;
        }
        return t;
    }();

    std::vector<unsigned char> out;
    int val = 0;
    int valb = -8;
    for (unsigned char c : encoded) {
        if (kTable[c] == -1) {
            if (c == '=') break;
            continue;
        }
        val = (val << 6) + kTable[c];
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<unsigned char>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

bool write_mirror_from_b64(const std::string& blob_b64, const std::filesystem::path& mirror_path) {
    if (blob_b64.empty()) return false;
    auto bytes = base64_decode(blob_b64);
    if (bytes.size() < 4 || bytes[0] != 'S' || bytes[1] != 'M' || bytes[2] != 'V' || bytes[3] != '2') {
        return false;
    }

    std::error_code ec;
    if (mirror_path.has_parent_path()) {
        std::filesystem::create_directories(mirror_path.parent_path(), ec);
    }

    std::ofstream out(mirror_path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

std::string build_ssh_base(const core::app_config_data& config) {
    std::string cmd = "ssh -o BatchMode=yes -o ConnectTimeout=10 -p " + std::to_string(config.port);
    if (!config.identity_file.empty()) {
        cmd += " -i \"" + config.identity_file + "\"";
    }
    cmd += " " + config.username + "@" + config.host_address;
    return cmd;
}

std::string build_scp_base(const core::app_config_data& config) {
    std::string cmd = "scp -o BatchMode=yes -o ConnectTimeout=10 -P " + std::to_string(config.port);
    if (!config.identity_file.empty()) {
        cmd += " -i \"" + config.identity_file + "\"";
    }
    return cmd;
}

std::filesystem::path locate_local_rpi_service_dir(const std::filesystem::path& exe_dir) {
    const std::vector<std::filesystem::path> candidates = {
        std::filesystem::current_path() / "rpi" / "service",
        exe_dir / "rpi" / "service",
        exe_dir.parent_path() / "rpi" / "service",
        exe_dir.parent_path().parent_path() / "rpi" / "service",
    };
    for (const auto& dir : candidates) {
        if (std::filesystem::exists(dir / "smartssh_vault_service.py")) {
            return dir;
        }
    }
    return {};
}

std::filesystem::path locate_daemon_binary(const std::filesystem::path& self_exe_path) {
    if (!self_exe_path.empty() && std::filesystem::exists(self_exe_path)) {
        return self_exe_path;
    }
    return {};
}

} // namespace

std::filesystem::path password_manager_installer::get_default_mirror_path() {
    return std::filesystem::path(get_home_env()) / ".smartssh" / "vault.enc.bak";
}

std::filesystem::path password_manager_installer::get_default_daemon_install_dir() {
#ifdef _WIN32
    const char* local_app_data = std::getenv("LOCALAPPDATA");
    if (local_app_data) {
        return std::filesystem::path(local_app_data) / "SmartSSH";
    }
    return std::filesystem::path(get_home_env()) / ".smartssh" / "bin";
#else
    return std::filesystem::path(get_home_env()) / ".local" / "bin";
#endif
}

bool password_manager_installer::deploy_rpi_vault_service(const core::app_config_data& config,
                                                          const std::filesystem::path& local_service_dir) {
    const auto py_src = local_service_dir / "smartssh_vault_service.py";
    const auto req_src = local_service_dir / "requirements.txt";
    const auto sh_src = local_service_dir / "install_vault_service.sh";

    if (!std::filesystem::exists(py_src) || !std::filesystem::exists(req_src) || !std::filesystem::exists(sh_src)) {
        ui::print_error("Missing RPi vault service files in: " + local_service_dir.string());
        return false;
    }

    const std::string ssh_base = build_ssh_base(config);
    const std::string scp_base = build_scp_base(config);
    const std::string target = config.username + "@" + config.host_address;

    auto mkdir_res = utils::run_command(ssh_base + " \"bash -c 'mkdir -p ~/.smartssh/service && chmod 700 ~/.smartssh ~/.smartssh/service'\"");
    if (mkdir_res.exit_code != 0) {
        ui::print_error("Failed to prepare ~/.smartssh/service on RPi: " + mkdir_res.stdout_str);
        return false;
    }

    std::string scp_cmd = scp_base + " \"" + py_src.string() + "\" \"" + req_src.string() + "\" \"" + sh_src.string() + "\" " +
                          target + ":~/.smartssh/service/";
    auto scp_res = utils::run_command(scp_cmd);
    if (scp_res.exit_code != 0) {
        ui::print_error("Failed to upload vault service files to RPi: " + scp_res.stdout_str);
        return false;
    }

    auto install_res = utils::run_command(
        ssh_base + " \"bash -c 'sed -i s/\\\\r\\$// ~/.smartssh/service/install_vault_service.sh ~/.smartssh/service/smartssh_vault_service.py && chmod 700 ~/.smartssh/service/install_vault_service.sh && ~/.smartssh/service/install_vault_service.sh'\"");
    if (install_res.exit_code != 0) {
        ui::print_error("Failed to install smartssh-vault-service on RPi:\n" + install_res.stdout_str);
        return false;
    }

    return true;
}

bool password_manager_installer::initialize_or_link_remote_vault(const core::app_config_data& config,
                                                                 const std::filesystem::path& mirror_path,
                                                                 bool& out_mirror_saved) {
    out_mirror_saved = false;
    const std::string ssh_base = build_ssh_base(config);

    // Check if user already has a vault on RPi (multi-device scenario)
    auto exists_res = utils::run_command(ssh_base + " \"test -f ~/.smartssh/vault.enc\"");
    if (exists_res.exit_code == 0) {
        ui::print_info("Existing encrypted vault detected on Raspberry Pi for user '" + config.username + "'. Linking this device...");
        auto export_res = utils::run_command(ssh_base + " \"~/.local/bin/smartssh-vault-service export-blob\"");
        if (export_res.exit_code == 0) {
            std::string blob_b64 = extract_json_string_field(export_res.stdout_str, "vault_blob");
            out_mirror_saved = write_mirror_from_b64(blob_b64, mirror_path);
        }
        return true;
    }

    ui::print_info("No vault exists yet for '" + config.username + "' on Raspberry Pi. Let's create one.");
    std::string mp1 = ui::prompt_password("Create Master Password for your RPi Vault");
    if (mp1.empty()) {
        ui::print_error("Master Password cannot be empty.");
        return false;
    }
    std::string mp2 = ui::prompt_password("Confirm Master Password");
    if (mp1 != mp2) {
        utils::secure_zero(mp1);
        utils::secure_zero(mp2);
        ui::print_error("Master Passwords do not match.");
        return false;
    }
    utils::secure_zero(mp2);

    std::string payload = "{\"master_password\":\"" + escape_json_string(mp1) + "\"}\n";
    utils::secure_zero(mp1);

    auto init_res = utils::run_command_with_stdin(
        ssh_base + " \"~/.local/bin/smartssh-vault-service init\"",
        payload);
    utils::secure_zero(payload);

    if (init_res.exit_code != 0 || extract_json_string_field(init_res.stdout_str, "status") != "ok") {
        ui::print_error("Failed to initialize RPi vault: " + init_res.stdout_str);
        return false;
    }

    std::string blob_b64 = extract_json_string_field(init_res.stdout_str, "vault_blob");
    out_mirror_saved = write_mirror_from_b64(blob_b64, mirror_path);
    return true;
}

bool password_manager_installer::install_local_daemon(const std::filesystem::path& daemon_source_binary,
                                                      std::string& out_installed_path) {
    if (daemon_source_binary.empty() || !std::filesystem::exists(daemon_source_binary)) {
        ui::print_warning("smartssh-pw-daemon binary not found next to smartssh-setup. Skipping local daemon autostart.");
        return false;
    }

    const auto install_dir = get_default_daemon_install_dir();
    std::error_code ec;
    std::filesystem::create_directories(install_dir, ec);
    if (ec) {
        ui::print_error("Failed to create daemon install directory: " + install_dir.string());
        return false;
    }

    const auto dest_path = install_dir / daemon_source_binary.filename();
    std::filesystem::copy_file(daemon_source_binary, dest_path, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        ui::print_error("Failed to copy daemon binary to: " + dest_path.string());
        return false;
    }

    out_installed_path = dest_path.string();

#ifdef _WIN32
    std::string reg_cmd = "reg add \"HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\" "
                          "/v \"SmartSSHPwDaemon\" /t REG_SZ /d \"\\\"" + dest_path.string() + "\\\" --daemon\" /f";
    auto reg_res = utils::run_command(reg_cmd);
    if (reg_res.exit_code != 0) {
        ui::print_warning("Binary copied, but failed to register Windows startup key: " + reg_res.stdout_str);
        return false;
    }

    // Start the background daemon immediately (detached, no console window)
    STARTUPINFOA si{};
    si.cb = sizeof(STARTUPINFOA);
    PROCESS_INFORMATION pi{};
    std::string launch_cmd = "\"" + dest_path.string() + "\" --daemon";
    std::vector<char> mutable_cmd(launch_cmd.begin(), launch_cmd.end());
    mutable_cmd.push_back('\0');
    if (CreateProcessA(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE,
                       DETACHED_PROCESS | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    return true;
#elif defined(__APPLE__)
    const auto launch_agents = std::filesystem::path(get_home_env()) / "Library" / "LaunchAgents";
    std::filesystem::create_directories(launch_agents, ec);
    const auto plist_path = launch_agents / "com.smartssh.pw-daemon.plist";
    std::ofstream plist(plist_path, std::ios::trunc);
    if (!plist.is_open()) return false;
    plist << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
          << "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
          << "<plist version=\"1.0\">\n<dict>\n"
          << "  <key>Label</key><string>com.smartssh.pw-daemon</string>\n"
          << "  <key>ProgramArguments</key><array><string>" << dest_path.string() << "</string><string>--daemon</string></array>\n"
          << "  <key>RunAtLoad</key><true/>\n"
          << "  <key>KeepAlive</key><true/>\n"
          << "</dict>\n</plist>\n";
    plist.close();
    (void)utils::run_command("launchctl unload \"" + plist_path.string() + "\" >/dev/null 2>&1; launchctl load -w \"" + plist_path.string() + "\"");
    return true;
#else
    (void)utils::run_command("chmod 700 \"" + dest_path.string() + "\"");
    const auto systemd_dir = std::filesystem::path(get_home_env()) / ".config" / "systemd" / "user";
    std::filesystem::create_directories(systemd_dir, ec);
    const auto unit_path = systemd_dir / "smartssh-pw-daemon.service";
    std::ofstream unit(unit_path, std::ios::trunc);
    if (!unit.is_open()) return false;
    unit << "[Unit]\n"
         << "Description=SmartSSH 2.0 Ephemeral Password Manager Hotkey Daemon\n"
         << "After=graphical-session.target\n\n"
         << "[Service]\n"
         << "ExecStart=" << dest_path.string() << " --daemon\n"
         << "Restart=on-failure\n\n"
         << "[Install]\n"
         << "WantedBy=default.target\n";
    unit.close();
    auto sys_res = utils::run_command("systemctl --user daemon-reload && systemctl --user enable --now smartssh-pw-daemon.service");
    return (sys_res.exit_code == 0);
#endif
}

password_manager_install_result password_manager_installer::run_install(const core::app_config_data& config,
                                                                        const std::filesystem::path& self_exe_path) {
    password_manager_install_result result;
    const auto mirror_path = get_default_mirror_path();
    result.mirror_path = mirror_path.string();
    const auto exe_dir = self_exe_path.has_parent_path() ? self_exe_path.parent_path() : std::filesystem::current_path();

    ui::print_info("Deploying smartssh-vault-service to Raspberry Pi...");
    const auto local_service_dir = locate_local_rpi_service_dir(exe_dir);
    if (local_service_dir.empty()) {
        result.error_message = "Could not locate rpi/service/ directory locally.";
        ui::print_warning(result.error_message);
    } else if (deploy_rpi_vault_service(config, local_service_dir)) {
        result.rpi_service_installed = true;
        ui::print_success("smartssh-vault-service installed on Raspberry Pi!");

        if (initialize_or_link_remote_vault(config, mirror_path, result.mirror_saved)) {
            result.vault_ready = true;
            ui::print_success("RPi encrypted vault is ready!");
            if (result.mirror_saved) {
                ui::print_success("Local encrypted failsafe mirror saved to: " + result.mirror_path);
            }
        }
    }

    ui::print_info("Installing background daemon (--daemon mode) and registering autostart...");
    const auto daemon_src = locate_daemon_binary(self_exe_path);
    if (install_local_daemon(daemon_src, result.daemon_path)) {
        result.daemon_installed = true;
        ui::print_success("Background daemon registered at: " + result.daemon_path + " --daemon");
    }

    return result;
}

} // namespace smart_ssh::installer

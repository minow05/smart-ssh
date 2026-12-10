#include "core/configuration.hpp"
#include "core/ssh_config.hpp"
#include "installer/feature_toggle.hpp"
#include "installer/password_manager_installer.hpp"
#include "modules/daemon/platform_autotype.hpp"
#include "modules/daemon/vault_client.hpp"
#include "modules/docker/docker_manager.hpp"
#include "modules/samba/samba_manager.hpp"
#include "utils/exec.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool condition, const std::string& expr, const std::string& test_name) {
    if (!condition) {
        throw std::runtime_error(test_name + " failed assertion: " + expr);
    }
}

#define EXPECT_TRUE(cond) check((cond), #cond, __func__)

template <typename Fn>
void run_test(const char* name, Fn&& fn) {
    try {
        fn();
        std::cout << "[PASS] " << name << "\n";
        ++g_passed;
    } catch (const std::exception& ex) {
        std::cerr << "[FAIL] " << name << ": " << ex.what() << "\n";
        ++g_failed;
    }
}

std::filesystem::path make_temp_dir(const std::string& suffix) {
    auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto dir = std::filesystem::temp_directory_path() / ("smartssh_test_" + suffix + "_" + std::to_string(stamp));
    std::filesystem::create_directories(dir);
    return dir;
}

void test_secure_zero() {
    std::string secret = "SuperSecretMasterPassword123!";
    smart_ssh::utils::secure_zero(secret);
    EXPECT_TRUE(secret.empty());
}

void test_run_command_basic() {
    auto res = smart_ssh::utils::run_command("echo smartssh_ok");
    EXPECT_TRUE(res.exit_code == 0);
    EXPECT_TRUE(res.stdout_str.find("smartssh_ok") != std::string::npos);
}

void test_run_command_with_stdin_pipe() {
#ifdef _WIN32
    auto res = smart_ssh::utils::run_command_with_stdin("findstr .*", "ephemeral_secret_line\n");
#else
    auto res = smart_ssh::utils::run_command_with_stdin("cat", "ephemeral_secret_line\n");
#endif
    EXPECT_TRUE(res.exit_code == 0);
    EXPECT_TRUE(res.stdout_str.find("ephemeral_secret_line") != std::string::npos);
}

void test_configuration_roundtrip() {
    auto tmp = make_temp_dir("cfg");
    auto cfg_path = tmp / "smartssh_config.cfg";

    smart_ssh::core::configuration cfg(cfg_path);
    smart_ssh::core::app_config_data data;
    data.host_alias = "minow.rpi";
    data.host_address = "172.30.0.1";
    data.username = "minow";
    data.port = 2222;
    data.identity_file = "/home/minow/.ssh/id_ed25519";
    data.is_configured = true;
    data.custom_settings["password_manager_enabled"] = "true";
    data.custom_settings["daemon_hotkey"] = "Ctrl+Shift+L";

    cfg.set_data(data);
    EXPECT_TRUE(cfg.save());

    smart_ssh::core::configuration loaded(cfg_path);
    EXPECT_TRUE(loaded.load());
    EXPECT_TRUE(loaded.is_configured());
    EXPECT_TRUE(loaded.get_data().host_address == "172.30.0.1");
    EXPECT_TRUE(loaded.get_data().username == "minow");
    EXPECT_TRUE(loaded.get_data().port == 2222);
    EXPECT_TRUE(loaded.get_data().custom_settings.at("password_manager_enabled") == "true");
    EXPECT_TRUE(loaded.get_data().custom_settings.at("daemon_hotkey") == "Ctrl+Shift+L");

    EXPECT_TRUE(loaded.reset());
    EXPECT_TRUE(!loaded.is_configured());
    EXPECT_TRUE(!std::filesystem::exists(cfg_path));

    std::filesystem::remove_all(tmp);
}

void test_ssh_config_roundtrip() {
    auto tmp = make_temp_dir("sshcfg");
    auto ssh_cfg_path = tmp / "config";

    smart_ssh::core::ssh_config cfg(ssh_cfg_path);
    smart_ssh::core::host_entry entry;
    entry.name = "rpi-v2";
    entry.host_name = "minow.rpi";
    entry.user = "minow";
    entry.port = 22;
    entry.identity_file = "/keys/id_ed25519";

    cfg.add_or_update_entry(entry);
    EXPECT_TRUE(cfg.save());

    smart_ssh::core::ssh_config reloaded(ssh_cfg_path);
    EXPECT_TRUE(reloaded.load());
    auto* found = reloaded.find_entry("rpi-v2");
    EXPECT_TRUE(found != nullptr);
    EXPECT_TRUE(found->host_name == "minow.rpi");
    EXPECT_TRUE(found->user == "minow");

    std::filesystem::remove_all(tmp);
}

void test_feature_flags_v2_defaults() {
    smart_ssh::installer::feature_flags flags;
    EXPECT_TRUE(flags.ssh_keys);
    EXPECT_TRUE(flags.samba_storage);
    EXPECT_TRUE(flags.password_manager);
    EXPECT_TRUE(!flags.docker_hosting);
}

void test_password_manager_installer_paths() {
    auto mirror = smart_ssh::installer::password_manager_installer::get_default_mirror_path();
    auto daemon_dir = smart_ssh::installer::password_manager_installer::get_default_daemon_install_dir();
    EXPECT_TRUE(mirror.filename() == "vault.enc.bak");
    EXPECT_TRUE(!daemon_dir.empty());
}

void test_samba_module_host_resolution() {
    smart_ssh::core::active_session sess;
    sess.host_address = "minow.rpi";
    EXPECT_TRUE(smart_ssh::modules::samba::resolve_samba_host(sess) == "172.30.0.1");

    sess.host_address = "192.168.1.50";
    EXPECT_TRUE(smart_ssh::modules::samba::resolve_samba_host(sess) == "192.168.1.50");
}

void test_docker_module_skeleton() {
    smart_ssh::core::app_config_data cfg;
    EXPECT_TRUE(!smart_ssh::modules::docker::docker_manager::is_remote_docker_available(cfg));
    EXPECT_TRUE(smart_ssh::modules::docker::docker_manager::list_containers(cfg).empty());
}

void test_daemon_normalize_app_id() {
    EXPECT_TRUE(smart_ssh::daemon::normalize_app_id("C:\\Program Files\\Google\\Chrome\\chrome.exe",
                                                    "Sign in to GitHub - GitHub - Google Chrome") == "chrome:github");
    EXPECT_TRUE(smart_ssh::daemon::normalize_app_id("firefox", "Discord — Mozilla Firefox") == "firefox:discord");
    EXPECT_TRUE(smart_ssh::daemon::normalize_app_id("Steam.exe", "Steam Login") == "steam");
    EXPECT_TRUE(smart_ssh::daemon::normalize_app_id("", "") == "app");
}

void test_daemon_base64_and_mirror_header() {
    auto tmp = make_temp_dir("mirror");
    auto mirror_path = tmp / "vault.enc.bak";

    // Build a synthetic SMV2 blob (48-byte header + 16-byte tag) with version = 42
    std::vector<unsigned char> blob(64, 0xAB);
    blob[0] = 'S'; blob[1] = 'M'; blob[2] = 'V'; blob[3] = '2';
    blob[4] = 0; blob[5] = 1; // format v1
    for (int i = 6; i < 13; ++i) blob[static_cast<std::size_t>(i)] = 0;
    blob[13] = 42; // monotonic vault_version = 42

    std::string b64 = smart_ssh::daemon::vault_client::base64_encode(blob);
    auto decoded = smart_ssh::daemon::vault_client::base64_decode(b64);
    EXPECT_TRUE(decoded == blob);

    EXPECT_TRUE(smart_ssh::daemon::vault_client::save_encrypted_mirror(b64, mirror_path));
    auto ver = smart_ssh::daemon::vault_client::read_local_vault_version(mirror_path);
    EXPECT_TRUE(ver.has_value());
    EXPECT_TRUE(*ver == 42);

    // Reject non-SMV2 blobs
    std::vector<unsigned char> bad(64, 0x00);
    EXPECT_TRUE(!smart_ssh::daemon::vault_client::save_encrypted_mirror(
        smart_ssh::daemon::vault_client::base64_encode(bad), mirror_path));

    std::filesystem::remove_all(tmp);
}

void test_daemon_scoped_secret() {
    smart_ssh::daemon::scoped_secret s("TransientMasterPass!");
    EXPECT_TRUE(!s.value.empty());
    smart_ssh::utils::secure_zero(s.value);
    EXPECT_TRUE(s.value.empty());
}

} // namespace

int main() {
    run_test("utils::secure_zero", test_secure_zero);
    run_test("utils::run_command", test_run_command_basic);
    run_test("utils::run_command_with_stdin", test_run_command_with_stdin_pipe);
    run_test("core::configuration_roundtrip", test_configuration_roundtrip);
    run_test("core::ssh_config_roundtrip", test_ssh_config_roundtrip);
    run_test("installer::feature_flags_v2_defaults", test_feature_flags_v2_defaults);
    run_test("installer::password_manager_installer_paths", test_password_manager_installer_paths);
    run_test("modules::samba::resolve_samba_host", test_samba_module_host_resolution);
    run_test("modules::docker::skeleton", test_docker_module_skeleton);
    run_test("modules::daemon::normalize_app_id", test_daemon_normalize_app_id);
    run_test("modules::daemon::base64_and_mirror_header", test_daemon_base64_and_mirror_header);
    run_test("modules::daemon::scoped_secret", test_daemon_scoped_secret);

    std::cout << "\nC++ unit tests summary: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}

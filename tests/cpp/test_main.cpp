#include <gtest/gtest.h>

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
#include <string>
#include <vector>

namespace {

std::filesystem::path make_temp_dir(const std::string& suffix) {
    auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto dir = std::filesystem::temp_directory_path() / ("smartssh_gtest_" + suffix + "_" + std::to_string(stamp));
    std::filesystem::create_directories(dir);
    return dir;
}

} // namespace

TEST(UtilsTest, SecureZeroClearsBuffer) {
    std::string secret = "SuperSecretMasterPassword123!";
    smart_ssh::utils::secure_zero(secret);
    EXPECT_TRUE(secret.empty());
}

TEST(UtilsTest, RunCommandCapturesStdout) {
    auto res = smart_ssh::utils::run_command("echo smartssh_ok");
    EXPECT_EQ(res.exit_code, 0);
    EXPECT_NE(res.stdout_str.find("smartssh_ok"), std::string::npos);
}

TEST(UtilsTest, RunCommandWithStdinPipe) {
#ifdef _WIN32
    auto res = smart_ssh::utils::run_command_with_stdin("findstr .*", "ephemeral_secret_line\n");
#else
    auto res = smart_ssh::utils::run_command_with_stdin("cat", "ephemeral_secret_line\n");
#endif
    EXPECT_EQ(res.exit_code, 0);
    EXPECT_NE(res.stdout_str.find("ephemeral_secret_line"), std::string::npos);
}

TEST(CoreTest, ConfigurationSaveLoadResetRoundtrip) {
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
    ASSERT_TRUE(cfg.save());

    smart_ssh::core::configuration loaded(cfg_path);
    ASSERT_TRUE(loaded.load());
    EXPECT_TRUE(loaded.is_configured());
    EXPECT_EQ(loaded.get_data().host_address, "172.30.0.1");
    EXPECT_EQ(loaded.get_data().username, "minow");
    EXPECT_EQ(loaded.get_data().port, 2222);
    EXPECT_EQ(loaded.get_data().custom_settings.at("password_manager_enabled"), "true");
    EXPECT_EQ(loaded.get_data().custom_settings.at("daemon_hotkey"), "Ctrl+Shift+L");

    EXPECT_TRUE(loaded.reset());
    EXPECT_FALSE(loaded.is_configured());
    EXPECT_FALSE(std::filesystem::exists(cfg_path));

    std::filesystem::remove_all(tmp);
}

TEST(CoreTest, SshConfigSaveReloadRoundtrip) {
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
    ASSERT_TRUE(cfg.save());

    smart_ssh::core::ssh_config reloaded(ssh_cfg_path);
    ASSERT_TRUE(reloaded.load());
    auto* found = reloaded.find_entry("rpi-v2");
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->host_name, "minow.rpi");
    EXPECT_EQ(found->user, "minow");

    std::filesystem::remove_all(tmp);
}

TEST(InstallerTest, FeatureFlagsV2Defaults) {
    smart_ssh::installer::feature_flags flags;
    EXPECT_TRUE(flags.ssh_keys);
    EXPECT_TRUE(flags.samba_storage);
    EXPECT_TRUE(flags.password_manager);
    EXPECT_FALSE(flags.docker_hosting);
}

TEST(InstallerTest, PasswordManagerInstallerDefaultPaths) {
    auto mirror = smart_ssh::installer::password_manager_installer::get_default_mirror_path();
    auto daemon_dir = smart_ssh::installer::password_manager_installer::get_default_daemon_install_dir();
    EXPECT_EQ(mirror.filename(), "vault.enc.bak");
    EXPECT_FALSE(daemon_dir.empty());
}

TEST(SambaModuleTest, ResolveSambaHostMapsRpiAliases) {
    smart_ssh::core::active_session sess;
    sess.host_address = "minow.rpi";
    EXPECT_EQ(smart_ssh::modules::samba::resolve_samba_host(sess), "172.30.0.1");

    sess.host_address = "192.168.1.50";
    EXPECT_EQ(smart_ssh::modules::samba::resolve_samba_host(sess), "192.168.1.50");
}

TEST(DockerModuleTest, SkeletonReturnsSafeDefaults) {
    smart_ssh::core::app_config_data cfg;
    EXPECT_FALSE(smart_ssh::modules::docker::docker_manager::is_remote_docker_available(cfg));
    EXPECT_TRUE(smart_ssh::modules::docker::docker_manager::list_containers(cfg).empty());
}

TEST(DaemonModuleTest, NormalizeAppIdForBrowsersAndApps) {
    EXPECT_EQ(smart_ssh::daemon::normalize_app_id(
                  "C:\\Program Files\\Google\\Chrome\\chrome.exe",
                  "Sign in to GitHub - GitHub - Google Chrome"),
              "chrome:github");
    EXPECT_EQ(smart_ssh::daemon::normalize_app_id("firefox", "Discord — Mozilla Firefox"), "firefox:discord");
    EXPECT_EQ(smart_ssh::daemon::normalize_app_id("Steam.exe", "Steam Login"), "steam");
    EXPECT_EQ(smart_ssh::daemon::normalize_app_id("", ""), "app");
}

TEST(DaemonModuleTest, Base64AndSmv2MirrorVersionRoundtrip) {
    auto tmp = make_temp_dir("mirror");
    auto mirror_path = tmp / "vault.enc.bak";

    std::vector<unsigned char> blob(64, 0xAB);
    blob[0] = 'S'; blob[1] = 'M'; blob[2] = 'V'; blob[3] = '2';
    blob[4] = 0; blob[5] = 1;
    for (std::size_t i = 6; i < 13; ++i) blob[i] = 0;
    blob[13] = 42;

    std::string b64 = smart_ssh::daemon::vault_client::base64_encode(blob);
    EXPECT_EQ(smart_ssh::daemon::vault_client::base64_decode(b64), blob);

    ASSERT_TRUE(smart_ssh::daemon::vault_client::save_encrypted_mirror(b64, mirror_path));
    auto ver = smart_ssh::daemon::vault_client::read_local_vault_version(mirror_path);
    ASSERT_TRUE(ver.has_value());
    EXPECT_EQ(*ver, 42u);

    std::vector<unsigned char> bad(64, 0x00);
    EXPECT_FALSE(smart_ssh::daemon::vault_client::save_encrypted_mirror(
        smart_ssh::daemon::vault_client::base64_encode(bad), mirror_path));

    std::filesystem::remove_all(tmp);
}

TEST(DaemonModuleTest, ScopedSecretZeroesBuffer) {
    smart_ssh::daemon::scoped_secret s("TransientMasterPass!");
    EXPECT_FALSE(s.value.empty());
    smart_ssh::utils::secure_zero(s.value);
    EXPECT_TRUE(s.value.empty());
}

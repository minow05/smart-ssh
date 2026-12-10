#pragma once

#include "core/configuration.hpp"
#include "utils/exec.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace smart_ssh::daemon {

/**
 * @brief RAII wrapper that guarantees secure_zero() on scope exit.
 */
struct scoped_secret {
    std::string value;

    scoped_secret() = default;
    explicit scoped_secret(std::string s) : value(std::move(s)) {}
    ~scoped_secret() { utils::secure_zero(value); }

    scoped_secret(const scoped_secret&) = delete;
    scoped_secret& operator=(const scoped_secret&) = delete;
    scoped_secret(scoped_secret&&) noexcept = default;
    scoped_secret& operator=(scoped_secret&&) noexcept = default;
};

struct vault_pull_result {
    bool ok{false};
    bool created{false};
    bool used_offline_fallback{false};
    bool mirror_updated{false};
    std::uint64_t vault_version{0};
    scoped_secret password;
    std::string error_message;
};

struct vault_sync_result {
    bool ok{false};
    std::uint64_t synced_version{0};
    std::string error_message;
};

class vault_client {
public:
    // Base64 helpers (used for encrypted vault_blob transport & failsafe mirror)
    static std::string base64_encode(const std::vector<unsigned char>& bytes);
    static std::vector<unsigned char> base64_decode(const std::string& encoded);

    // Parse monotonic 64-bit vault version from an SMV2 binary file without decrypting
    static std::optional<std::uint64_t> read_local_vault_version(const std::filesystem::path& vault_path);

    // Atomically save a base64-encoded SMV2 encrypted vault blob to local failsafe mirror
    static bool save_encrypted_mirror(const std::string& blob_b64, const std::filesystem::path& mirror_path);

    // Resolve configured or default local mirror path (~/.smartssh/vault.enc.bak)
    static std::filesystem::path resolve_mirror_path(const core::app_config_data& config);

    // Ephemeral one-shot SSH call to `smartssh-vault-service get-or-create`
    // Falls back to local offline mirror if RPi is unreachable and Python service script is available
    static vault_pull_result request_get_or_create(const core::app_config_data& config,
                                                   const std::string& app_id,
                                                   const std::string& master_password);

    // Push a newer local failsafe mirror back to the RPi when connection is live again
    static vault_sync_result sync_mirror_to_server(const core::app_config_data& config,
                                                   const std::string& master_password);
};

} // namespace smart_ssh::daemon

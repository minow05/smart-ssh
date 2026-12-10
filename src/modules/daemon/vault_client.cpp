#include "vault_client.hpp"

#include <array>
#include <cstdlib>
#include <fstream>

namespace smart_ssh::daemon {

namespace {

constexpr std::size_t kSmv2HeaderSize = 48; // >4sHQIII16s12s

std::string get_home_dir() {
#ifdef _WIN32
    const char* val = std::getenv("USERPROFILE");
#else
    const char* val = std::getenv("HOME");
#endif
    return val ? std::string(val) : ".";
}

std::string escape_json(const std::string& input) {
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

std::string extract_json_string(const std::string& json_str, const std::string& field) {
    const std::string key = "\"" + field + "\"";
    auto pos = json_str.find(key);
    if (pos == std::string::npos) return "";
    pos = json_str.find(':', pos + key.size());
    if (pos == std::string::npos) return "";
    pos = json_str.find('\"', pos + 1);
    if (pos == std::string::npos) return "";
    ++pos;
    std::string val;
    while (pos < json_str.size()) {
        char c = json_str[pos++];
        if (c == '\\' && pos < json_str.size()) {
            char next = json_str[pos++];
            switch (next) {
                case 'n': val.push_back('\n'); break;
                case 'r': val.push_back('\r'); break;
                case 't': val.push_back('\t'); break;
                case '\"': val.push_back('\"'); break;
                case '\\': val.push_back('\\'); break;
                default: val.push_back(next); break;
            }
        } else if (c == '\"') {
            break;
        } else {
            val.push_back(c);
        }
    }
    return val;
}

bool extract_json_bool(const std::string& json_str, const std::string& field) {
    const std::string key = "\"" + field + "\"";
    auto pos = json_str.find(key);
    if (pos == std::string::npos) return false;
    pos = json_str.find(':', pos + key.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json_str.size() && (json_str[pos] == ' ' || json_str[pos] == '\t')) ++pos;
    return json_str.compare(pos, 4, "true") == 0;
}

std::uint64_t extract_json_uint64(const std::string& json_str, const std::string& field) {
    const std::string key = "\"" + field + "\"";
    auto pos = json_str.find(key);
    if (pos == std::string::npos) return 0;
    pos = json_str.find(':', pos + key.size());
    if (pos == std::string::npos) return 0;
    ++pos;
    while (pos < json_str.size() && (json_str[pos] == ' ' || json_str[pos] == '\t')) ++pos;
    std::uint64_t result = 0;
    while (pos < json_str.size() && json_str[pos] >= '0' && json_str[pos] <= '9') {
        result = result * 10 + static_cast<std::uint64_t>(json_str[pos] - '0');
        ++pos;
    }
    return result;
}

std::string build_ephemeral_ssh_cmd(const core::app_config_data& config, const std::string& remote_subcmd) {
    std::string cmd = "ssh -o BatchMode=yes -o ConnectTimeout=8 -o ControlMaster=no -p " +
                      std::to_string(config.port);
    if (!config.identity_file.empty()) {
        cmd += " -i \"" + config.identity_file + "\"";
    }
    cmd += " " + config.username + "@" + config.host_address +
           " \"~/.local/bin/smartssh-vault-service " + remote_subcmd + "\"";
    return cmd;
}

std::filesystem::path find_local_offline_vault_script() {
    const std::vector<std::filesystem::path> candidates = {
        std::filesystem::current_path() / "rpi" / "service" / "smartssh_vault_service.py",
        std::filesystem::path(get_home_dir()) / ".smartssh" / "service" / "smartssh_vault_service.py",
    };
    for (const auto& p : candidates) {
        if (std::filesystem::exists(p)) {
            return p;
        }
    }
    return {};
}

} // namespace

std::string vault_client::base64_encode(const std::vector<unsigned char>& bytes) {
    static constexpr char kChars[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((bytes.size() + 2) / 3) * 4);
    int val = 0;
    int valb = -6;
    for (unsigned char c : bytes) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(kChars[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) {
        out.push_back(kChars[((val << 8) >> (valb + 8)) & 0x3F]);
    }
    while (out.size() % 4 != 0) {
        out.push_back('=');
    }
    return out;
}

std::vector<unsigned char> vault_client::base64_decode(const std::string& encoded) {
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

std::optional<std::uint64_t> vault_client::read_local_vault_version(const std::filesystem::path& vault_path) {
    std::ifstream in(vault_path, std::ios::binary);
    if (!in.is_open()) return std::nullopt;

    std::array<unsigned char, kSmv2HeaderSize> hdr{};
    in.read(reinterpret_cast<char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
    if (in.gcount() < static_cast<std::streamsize>(kSmv2HeaderSize)) {
        return std::nullopt;
    }
    if (hdr[0] != 'S' || hdr[1] != 'M' || hdr[2] != 'V' || hdr[3] != '2') {
        return std::nullopt;
    }

    // Offset 6..13: big-endian uint64 monotonic vault_version
    std::uint64_t version = 0;
    for (std::size_t i = 6; i < 14; ++i) {
        version = (version << 8) | static_cast<std::uint64_t>(hdr[i]);
    }
    return version;
}

bool vault_client::save_encrypted_mirror(const std::string& blob_b64, const std::filesystem::path& mirror_path) {
    if (blob_b64.empty()) return false;
    auto bytes = base64_decode(blob_b64);
    if (bytes.size() < kSmv2HeaderSize + 16 ||
        bytes[0] != 'S' || bytes[1] != 'M' || bytes[2] != 'V' || bytes[3] != '2') {
        return false;
    }

    std::error_code ec;
    if (mirror_path.has_parent_path()) {
        std::filesystem::create_directories(mirror_path.parent_path(), ec);
    }

    auto tmp_path = mirror_path;
    tmp_path += ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!out.good()) return false;
    }

    std::filesystem::rename(tmp_path, mirror_path, ec);
    if (ec) {
        // On Windows rename may fail if target exists
        std::filesystem::remove(mirror_path, ec);
        ec.clear();
        std::filesystem::rename(tmp_path, mirror_path, ec);
    }
    return !ec;
}

std::filesystem::path vault_client::resolve_mirror_path(const core::app_config_data& config) {
    auto it = config.custom_settings.find("vault_mirror_path");
    if (it != config.custom_settings.end() && !it->second.empty()) {
        return std::filesystem::path(it->second);
    }
    return std::filesystem::path(get_home_dir()) / ".smartssh" / "vault.enc.bak";
}

vault_pull_result vault_client::request_get_or_create(const core::app_config_data& config,
                                                      const std::string& app_id,
                                                      const std::string& master_password) {
    vault_pull_result res;
    if (app_id.empty() || master_password.empty()) {
        res.error_message = "app_id and master_password must be non-empty.";
        return res;
    }

    const auto mirror_path = resolve_mirror_path(config);

    // If local mirror was modified offline, attempt live resync to RPi first
    const auto dirty_flag = mirror_path.parent_path() / ".mirror_dirty";
    if (std::filesystem::exists(dirty_flag)) {
        auto sync_res = sync_mirror_to_server(config, master_password);
        if (sync_res.ok) {
            std::error_code ec;
            std::filesystem::remove(dirty_flag, ec);
        }
    }

    scoped_secret payload(
        "{\"master_password\":\"" + escape_json(master_password) +
        "\",\"app_id\":\"" + escape_json(app_id) +
        "\",\"include_blob\":true}\n");

    const std::string ssh_cmd = build_ephemeral_ssh_cmd(config, "get-or-create");
    auto exec_res = utils::run_command_with_stdin(ssh_cmd, payload.value);

    // Parse remote response; always wipe stdout_str after extraction since it carries password
    scoped_secret raw_out(std::move(exec_res.stdout_str));
    if (exec_res.exit_code == 0 && extract_json_string(raw_out.value, "status") == "ok") {
        res.ok = true;
        res.created = extract_json_bool(raw_out.value, "created");
        res.vault_version = extract_json_uint64(raw_out.value, "vault_version");
        res.password.value = extract_json_string(raw_out.value, "password");

        std::string blob_b64 = extract_json_string(raw_out.value, "vault_blob");
        if (!blob_b64.empty()) {
            res.mirror_updated = save_encrypted_mirror(blob_b64, mirror_path);
        }
        return res;
    }

    // If remote service explicitly returned a vault auth/logic error, do NOT treat as offline
    const std::string remote_err = extract_json_string(raw_out.value, "error");
    if (!remote_err.empty()) {
        res.error_message = "RPi vault error: " + remote_err;
        return res;
    }

    // RPi unreachable -> attempt offline failsafe using local encrypted mirror
    const auto offline_script = find_local_offline_vault_script();
    if (std::filesystem::exists(mirror_path) && !offline_script.empty()) {
#ifdef _WIN32
        const std::string py_cmd = "python";
#else
        const std::string py_cmd = "python3";
#endif
        const std::string local_cmd =
            py_cmd + " \"" + offline_script.string() + "\" get-or-create --vault \"" + mirror_path.string() + "\"";
        auto local_exec = utils::run_command_with_stdin(local_cmd, payload.value);
        scoped_secret local_out(std::move(local_exec.stdout_str));
        if (local_exec.exit_code == 0 && extract_json_string(local_out.value, "status") == "ok") {
            res.ok = true;
            res.used_offline_fallback = true;
            res.created = extract_json_bool(local_out.value, "created");
            res.vault_version = extract_json_uint64(local_out.value, "vault_version");
            res.password.value = extract_json_string(local_out.value, "password");
            if (res.created) {
                // Mark mirror dirty so next live connection pushes the update back to RPi
                std::ofstream marker(dirty_flag, std::ios::trunc);
                marker << res.vault_version << "\n";
            }
            return res;
        }
        const std::string local_err = extract_json_string(local_out.value, "error");
        res.error_message = local_err.empty() ? "Offline failsafe failed." : ("Offline failsafe: " + local_err);
        return res;
    }

    res.error_message = "Raspberry Pi unreachable and no offline failsafe mirror available.";
    return res;
}

vault_sync_result vault_client::sync_mirror_to_server(const core::app_config_data& config,
                                                      const std::string& master_password) {
    vault_sync_result res;
    const auto mirror_path = resolve_mirror_path(config);
    if (!std::filesystem::exists(mirror_path)) {
        res.error_message = "Local mirror not found: " + mirror_path.string();
        return res;
    }

    std::ifstream in(mirror_path, std::ios::binary);
    std::vector<unsigned char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (raw.size() < kSmv2HeaderSize + 16) {
        res.error_message = "Local mirror file is invalid or truncated.";
        return res;
    }

    const std::string blob_b64 = base64_encode(raw);
    scoped_secret payload(
        "{\"master_password\":\"" + escape_json(master_password) +
        "\",\"vault_blob\":\"" + blob_b64 + "\"}\n");

    const std::string ssh_cmd = build_ephemeral_ssh_cmd(config, "sync");
    auto exec_res = utils::run_command_with_stdin(ssh_cmd, payload.value);
    if (exec_res.exit_code == 0 && extract_json_string(exec_res.stdout_str, "status") == "ok") {
        res.ok = true;
        res.synced_version = extract_json_uint64(exec_res.stdout_str, "synced_version");
        return res;
    }

    const std::string err = extract_json_string(exec_res.stdout_str, "error");
    res.error_message = err.empty() ? ("Sync failed: " + exec_res.stdout_str) : err;
    return res;
}

} // namespace smart_ssh::daemon

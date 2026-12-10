# SmartSSH 2.0 — Architecture & Security Specification

## 1. Overview

SmartSSH 2.0 replaces the v1.0 interactive TUI management app (archived on branch `v1-ui`, tag `v1.0-ui`) with a **modular CLI Setup Wizard**, an **ephemeral Raspberry Pi Vault Service**, and an **optional PC Background Hotkey Daemon**.

All v1.0 infrastructure features (Ed25519 SSH key provisioning, automated RPi user creation, Samba user share mounting, and systemd self-healing watchdog) are preserved directly inside `smartssh-setup`.

---

## 2. System Components

### A. Setup Wizard (`src/` → `smartssh-setup`, C++20)
Launching `smartssh-setup` starts the interactive configuration wizard:
1. **SSH Key Authentication & User Provisioning:** Generates an Ed25519 keypair, deploys the public key, or runs `create_user.sh` via admin SSH to provision a new RPi user.
2. **Connection Verification:** Validates TCP/SSH reachability on port 22.
3. **Samba User Shares (`src/modules/samba/`):** Mounts the user's `Home` and global `shared` SMB shares.
4. **Password Manager Module (Optional):**
   - Deploys `rpi/service/` to `~/.smartssh/service/` on the RPi and installs an isolated venv (`~/.smartssh/venv`) + executable wrapper (`~/.local/bin/smartssh-vault-service`).
   - Initializes a new encrypted vault (passing the Master Password strictly over an OS stdin pipe, never CLI arguments) or links an existing multi-device vault.
   - Saves a local encrypted failsafe mirror (`~/.smartssh/vault.enc.bak`).
   - Registers `smartssh-setup --daemon` in OS autostart (Windows Registry `HKCU\...\Run`, Linux `systemd --user`, macOS `LaunchAgents`).
5. **Host Binding:** Saves `smartssh_config.cfg` and updates `~/.ssh/config`.

### B. Ephemeral RPi Vault Service (`rpi/service/smartssh_vault_service.py`, Python 3)
- Invoked strictly on demand via one-shot SSH (`ssh -i <key> <user>@<rpi> ~/.local/bin/smartssh-vault-service <cmd>`).
- **No persistent daemon, no open network ports, no long-lived unlocked state in RAM.**
- Supported commands (JSON over stdin/stdout):
  - `init` — creates a new `SMV2` encrypted vault (v1) and returns `vault_blob`.
  - `get-or-create` — returns existing password for `app_id`, or generates a new 32-char password, increments monotonic version, writes atomically, and returns `{ password, created, vault_version, vault_blob }`.
  - `sync` — accepts a client `vault_blob` only if its version is strictly greater than the server's current version and it authenticates with the Master Password.
  - `export-blob` — returns the encrypted `vault.enc` blob and current version for local mirroring / cold backups.

### C. Modular PC Services (`src/modules/`)
- **Password Daemon (`src/modules/daemon/` → `smartssh-setup --daemon`):** Registered in OS autostart only when Password Manager is enabled in the Setup Wizard. Listens for a global hotkey (`Ctrl+Shift+L`), identifies the active window (`app_id`), prompts for the Master Password, executes a one-shot ephemeral SSH call to `smartssh-vault-service get-or-create`, auto-types the password, updates the local encrypted mirror, and zeroes sensitive memory immediately.
- **Samba Manager (`src/modules/samba/`):** Cross-platform SMB share mounting, unmounting, and host resolution.
- **Docker Manager (`src/modules/docker/`):** Skeleton module reserved for future RPi container hosting.

---

## 3. Ephemeral Security Flow

```text
User presses Global Hotkey (Ctrl+Shift+L)
  │
  ▼
[smartssh-pw-daemon (PC)]
  1. Detects active window / process → app_id
  2. Prompts user for Master Password (never cached to disk)
  3. Opens a FRESH one-shot SSH session (Ed25519 key auth)
  4. Sends JSON { "master_password": "...", "app_id": "..." } via SSH stdin
  │
  ▼  (SSHv2 Encrypted Transport)
[smartssh-vault-service (RPi)]
  5. Derives 256-bit key: Argon2id(master_password, 16-byte per-vault salt)
  6. Decrypts ~/.smartssh/vault.enc (AES-256-GCM, header authenticated as AAD)
  7. Lookup app_id:
     - Missing → generates 32-char CSPRNG password, bumps version, writes atomically
     - Found   → reads existing password
  8. Outputs JSON response to stdout, zeroes key & master password buffers, EXITS
  │
  ▼  (SSH session closes immediately)
[smartssh-pw-daemon (PC)]
  9. Auto-types password & updates local encrypted mirror (~/.smartssh/vault.enc.bak)
 10. Zeroes password & master password buffers in RAM
```

---

## 4. Binary Vault Format (`SMV2`) & Cryptography

| Field / Layer | Specification |
| :--- | :--- |
| **Header Layout** | `>4sHQIII16s12s` — Magic (`SMV2`), Format v1, Monotonic `uint64` Version, Argon2id (`t=3`, `m=65536 KiB`, `p=2`), 16-byte Salt, 12-byte Nonce |
| **Key Derivation** | **Argon2id** with unique 16-byte random per-vault salt (blocks rainbow tables & isolates users) |
| **Encryption & Integrity** | **AES-256-GCM** with full header bound as AAD; fresh random 12-byte nonce on every write |
| **Password Policy** | **32 characters** via CSPRNG (`secrets`): guaranteed uppercase, lowercase, digits, special chars (`!@#$%^&*()-_=+[]{}|;:,.<>?`), Fisher-Yates shuffled |
| **Atomicity & Rotation** | Temp file (`0600`) → `fsync` → atomic `os.replace()`; rotates `vault.enc.1..3` |
| **Failsafe & Live Sync** | Encrypted mirror (`vault.enc.bak`) on authorized PCs; monotonic version check prevents stale overwrites during live resync |

---

## 5. Testing (`tests/`)

All automated tests live under `tests/` and integrate with CTest:
- **`tests/cpp/`** — C++20 unit tests covering `smartssh_utils` (`run_command_with_stdin`, `secure_zero`), `smartssh_core` (`configuration`, `ssh_config`), and `smartssh_installer` (`feature_flags`, `password_manager_installer` paths).
- **`tests/rpi/`** — Python `unittest` suite covering the 32-char password policy, `init` + `get-or-create` lifecycle, wrong master password rejection, AAD header tamper detection, backup rotation, live `sync` version conflict rejection, and end-to-end CLI stdio invocation.

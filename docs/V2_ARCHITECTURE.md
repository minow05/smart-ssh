# SmartSSH 2.0 — Modular Architecture & Security Specification

## 1. Vision & Scope

SmartSSH 2.0 pivots from a monolithic desktop UI application (archived on branch `v1-ui`, tag `v1.0-ui`) to a **modular, cross-platform CLI Setup Wizard + Background Services + Raspberry Pi Server** architecture.

All core 1.0 capabilities (SSH key provisioning, RPi user creation, Samba share configuration & mounting, RPi self-healing watchdog) are preserved without the GUI, and extended with a **security-first, ephemeral Password Manager**.

---

## 2. System Modules

The CLI Setup Wizard (`smartssh-setup`) installs and configures independent modules on the PC (Windows, Linux, macOS) and Raspberry Pi:

### Module 1: Core Infrastructure (from v1.0)
- **SSH Key Provisioning:** Generates Ed25519 keypairs on the client and installs them on the RPi.
- **User Provisioning:** Runs `create_user.sh` on the RPi to create the user account and home/shared directories.
- **Samba & User Shares:** Configures Samba credentials and mounts the user's network share on the PC.
- **RPi Watchdog:** Preserves systemd self-healing for `smbd`, `zerotier`, and `dnsmasq`.

### Module 2: Ephemeral Password Manager (New in v2.0)
- **PC Background Daemon (`smartssh-pw-daemon`, C++):**
  - Registers a **global hotkey** (e.g., `Ctrl+Shift+L`).
  - Detects the active application (`app_id` from process name / window title).
  - Prompts for the user's **Master Password** (minimal secure prompt; never cached to disk).
  - Executes a **one-shot ephemeral SSH call** to the RPi vault service.
  - Injects the returned password via **Auto-Type** (simulated keystrokes, avoiding the system clipboard) and immediately zeroes all sensitive buffers in RAM.
- **RPi Vault Service (`smartssh-vault-service`, Python + C++ crypto/helper):**
  - Per-user encrypted vault stored at `/home/<user>/.smartssh/vault.enc` (`chmod 600`).
  - Invoked **only on demand** via SSH forced-command or dedicated executable — **no persistent daemon, no open ports, no long-lived unlocked state**.

---

## 3. Security-First Ephemeral Flow

The system prioritizes **minimal attack surface** over speed. No tunnel stays open, and no vault stays unlocked in memory.

```text
User presses Global Hotkey (e.g., Ctrl+Shift+L)
  │
  ▼
[PC Service (C++)]
  1. Reads active window / process → app_id (e.g., "firefox:github.com" or "steam")
  2. Prompts user for Master Password (secure input, memory-locked buffer)
  3. Opens a FRESH one-shot SSH connection (Ed25519 key auth) to RPi:
     `ssh -i <key> <user>@<rpi> smartssh-vault get-or-create`
  4. Writes JSON payload to SSH stdin: { "master_password": "...", "app_id": "..." }
  │
  ▼  (Encrypted SSH Transport)
[RPi Vault (Python + C++)]
  5. Derives 256-bit key from Master Password + per-vault salt using Argon2id
  6. Decrypts `/home/<user>/.smartssh/vault.enc` (AES-256-GCM / XChaCha20-Poly1305)
  7. Checks if `app_id` exists:
     - IF false: generates a 32-char CSPRNG password, encrypts & atomically writes vault
     - IF true:  reads existing password
  8. Writes `{ "status": "ok", "password": "...", "created": true/false }` to stdout
  9. Zeroes master password, derived key, and plaintext vault in memory → EXITS
  │
  ▼  (SSH session closes immediately — "like it wasn't even there")
[PC Service (C++)]
 10. Auto-types password into the focused input field
 11. Zeroes password & master password buffers in RAM
```

---

## 4. Cryptographic Design

| Component | Algorithm / Standard | Notes |
| :--- | :--- | :--- |
| **Transport** | SSHv2 (Ed25519) | Mutual authentication via provisioned keys; ephemeral per-request connection |
| **Key Derivation** | Argon2id | High memory/time cost; unique 16-byte random salt per vault |
| **Vault Encryption** | AES-256-GCM (or XChaCha20-Poly1305) | Authenticated encryption; unique random nonce on every write |
| **Password Generation** | OS CSPRNG (`/dev/urandom` / `secrets`) | **32 characters**: guaranteed mix of uppercase (`A-Z`), lowercase (`a-z`), digits (`0-9`), and special characters (`!@#$%^&*()-_=+[]{}|;:,.<>?`), Fisher-Yates shuffled via CSPRNG |
| **Atomic Writes** | Write temp file (`0600`) → `fsync` → atomic `rename()` | Prevents vault corruption on power loss |
| **Multi-Device Access** | Master Password tied to RPi user | Any authorized device with an SSH key for `<user>` can unlock the same vault |
| **Disaster Recovery / Failsafe** | Encrypted `vault.enc` mirror + offline unlock + live resync | Syncs encrypted `vault.enc` (with monotonic version counter) to authorized PCs (and optional USB/cloud). If RPi fails or is offline, the PC can unlock/recover locally and automatically push updates back to the RPi when the connection is live again (rejecting stale overwrites via version check) |

---

## 5. Planned Repository Structure (2.0)

```text
smart-ssh/
├── cli/                  # C++ Cross-platform CLI Setup Wizard (smartssh-setup)
├── daemon/               # C++ PC Background Hotkey & Auto-Type Daemon (smartssh-pw-daemon)
├── rpi/
│   ├── scripts/          # Existing v1.0 provisioning & watchdog scripts (create_user.sh, etc.)
│   └── service/          # Python + C++ RPi Ephemeral Vault Service (smartssh-vault-service)
├── docs/
│   └── V2_ARCHITECTURE.md
└── CMakeLists.txt
```

---

## 6. Implementation Phases

1. **Phase 1 — Repo Cleanup & Scaffolding:** Remove v1.0 UI code from `main` (preserved in `v1-ui`), keep `rpi/` scripts, set up 2.0 CMake structure (`cli/`, `agent/`, `rpi/vault/`).
2. **Phase 2 — RPi Vault Engine (`rpi/vault/`):** Implement Argon2id + AES-256-GCM encrypted vault, `init` and `get-or-create` commands over stdin/stdout, atomic writes, and unit tests.
3. **Phase 3 — CLI Setup Wizard (`cli/`):** Port v1.0 SSH/Samba/user-provisioning logic into the modular CLI installer + add Module 2 (Password Manager setup & vault init).
4. **Phase 4 — PC Hotkey & Auto-Type Agent (`agent/`):** Implement cross-platform global hotkey, active window detection, secure master password prompt, one-shot SSH invocation, and Auto-Type injection.

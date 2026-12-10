# smart-ssh (v2.0)

Modular, security-first **CLI Setup Wizard**, **PC Background Daemon**, and **Raspberry Pi Ephemeral Vault Service** for automated SSH provisioning, Samba user shares, and zero-persistence password management.

> **Note:** Version 1.0 (interactive TUI app with live terminal, live SMB browser, and resource monitor) is preserved on branch `v1-ui` / tag `v1.0-ui`.

---

## Architecture Overview

SmartSSH 2.0 removes the interactive desktop/TUI management app and focuses on a clean, modular installer + services architecture (see [docs/V2_ARCHITECTURE.md](docs/V2_ARCHITECTURE.md) for the full technical & cryptographic specification):

1. **`smartssh-setup` (`src/`)** — Cross-platform C++20 Setup Wizard:
   - **Step 1:** Generates Ed25519 SSH keys and deploys them (or auto-provisions a new RPi user via `create_user.sh`).
   - **Step 2:** Verifies SSH connectivity to the Raspberry Pi.
   - **Step 3:** Configures and mounts Samba network shares (`Home` & `shared`) via `src/modules/samba/`.
   - **Step 4 (Optional):** Installs the **Ephemeral Password Manager**:
     - Deploys `smartssh-vault-service` into a dedicated Python venv on the RPi (`~/.smartssh/venv`).
     - Initializes a new per-user encrypted vault (or links an existing multi-device vault) and saves a local encrypted failsafe mirror (`~/.smartssh/vault.enc.bak`).
     - Registers `smartssh-setup --daemon` in OS autostart (Windows Registry Run, Linux `systemd --user`, macOS `LaunchAgents`).
2. **`smartssh-vault-service` (`rpi/service/`)** — Ephemeral Python RPi Vault Service:
   - Invoked on demand over a one-shot SSH stdio session — **no persistent daemon, no open ports, no long-lived unlocked vault in RAM**.
   - **Argon2id + 16-byte per-vault salt** → **AES-256-GCM** (header bound as AAD, random 12-byte nonce per write).
   - Generates **32-character CSPRNG passwords** (guaranteed uppercase, lowercase, digits, special characters, unbiased Fisher-Yates shuffle).
   - Atomic writes (`0600`), 3-generation backup rotation (`vault.enc.1..3`), and monotonic 64-bit versioning for safe live resync.
3. **Modular Services (`src/modules/`)**:
   - `src/modules/daemon/` — Password Manager background hotkey & auto-type daemon (`smartssh-setup --daemon`).
   - `src/modules/samba/` — Samba share host resolution, mounting, and unmounting.
   - `src/modules/docker/` — Docker container hosting module skeleton.

---

## Repository Layout

```text
smart-ssh/
├── src/
│   ├── core/             # Configuration, SSH config, key & connection management
│   ├── installer/        # Setup Wizard, feature flags, Password Manager installer
│   ├── modules/
│   │   ├── daemon/       # Password Manager daemon (--daemon)
│   │   ├── samba/        # Samba share mounting & configuration
│   │   └── docker/       # Docker module skeleton
│   ├── utils/            # Process execution (pipe stdin), secure memory zeroing, terminal
│   └── main.cpp
├── rpi/
│   ├── configs/          # RPi service & Samba configuration templates
│   ├── scripts/          # RPi provisioning & systemd watchdog scripts
│   └── service/          # smartssh-vault-service (Python ephemeral vault + installer)
├── tests/                # Dedicated test suite (C++ unit tests + Python vault tests)
├── docs/
│   └── V2_ARCHITECTURE.md
└── CMakeLists.txt
```

---

## How to Build

### Prerequisites
- **CMake** 3.16+
- **C++20 Compiler** (MSVC / Visual Studio 2022 on Windows, GCC or Clang on Linux/macOS)
- **Python 3.10+** (for RPi vault service & Python tests)

### Build Commands
```powershell
# Configure & Build (Windows PowerShell)
cmake -S . -B build
cmake --build build --config Release
```

```bash
# Configure & Build (Linux / macOS)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Compiled binary is placed in `build/out/`:
- `smartssh-setup` (`.exe` on Windows):
  - `smartssh-setup` — launches interactive Setup Wizard
  - `smartssh-setup --daemon` — runs background global hotkey daemon (`Ctrl+Shift+L`)
  - `smartssh-setup --pull [app_id]` — one-shot ephemeral password pull & Auto-Type
  - `smartssh-setup --sync` — pushes local failsafe mirror back to RPi when live

---

## Running Tests

All C++ and Python unit tests live in [tests/](tests/) and are registered with CTest:

```powershell
# Run full suite via CTest
ctest --test-dir build -C Debug --output-on-failure

# Or run Python RPi vault tests directly
python -m unittest discover -s tests/rpi -v
```

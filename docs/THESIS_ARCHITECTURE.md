# Engineering Thesis Architecture Specification: SmartSSH

**Thesis Title:** *Projekt i implementacja zdalnego dostępu do prywatnych zasobów plikowych z wykorzystaniem platformy Raspberry Pi*  
**Platform Target:** Single-Host Cross-Platform Client Application (primary verification on Windows) for Remote Raspberry Pi Resource Management  
**Language & Build:** C++20 | CMake (3.16+) | MSVC / Clang / GCC | GoogleTest (v1.14.0)

---

## 1. Executive Summary & System Model

SmartSSH is a dedicated single-host client application designed for secure remote access, Samba network drive management, user provisioning, and resource monitoring on a private Raspberry Pi server.

Unlike multi-host SSH connection managers (e.g. PuTTY, Termius), SmartSSH operates under a **Single-Host Binding Model**:
* Upon first execution, the client enters a **3-Step Setup Wizard** (`installer::setup_wizard`) that configures the target Raspberry Pi address and username, generates/deploys an `ed25519` SSH key pair (with optional remote user provisioning via `create_user.sh`), verifies TCP connectivity, and **offers built-in automatic Samba network drive mounting** for both the user's private Home share (`<user>`) and the Shared drive (`shared`).
* Once configured, the local application persists its configuration (`smartssh_config.cfg`) and synchronizes `~/.ssh/config`, directly loading the bound Raspberry Pi host on subsequent launches without prompting the user.
* Reconfiguration or binding to a different server is accomplished explicitly via **Settings → Reset Configuration & Re-run Setup Wizard**, which clears local client binding while leaving all remote Raspberry Pi files intact.

![SmartSSH System Architecture](images/smartssh_architecture_diagram.jpg)

```
┌─────────────────────────────────────────────────────────┐
│                     SmartSSH Client                     │
│                                                         │
│   ┌─────────────────────────────────────────────────┐   │
│   │               Presentation Layer                │   │
│   │        ┌───────────────┐     ┌───────────────┐  │   │
│   │        │ CLI (Current) │     │ GUI (Target)  │  │   │
│   │        └───────┬───────┘     └───────┬───────┘  │   │
│   └────────────────┼─────────────────────┼──────────┘   │
│                    │                     │              │
│   ┌────────────────▼─────────────────────▼──────────┐   │
│   │                Application Core                 │   │
│   │  ┌──────────────┐  ┌──────────────┐  ┌────────┐ │   │
│   │  │ Application  │  │ Configuration│  │ Session│ │   │
│   │  └──────────────┘  └──────────────┘  └────────┘ │   │
│   └────────────────────────┬────────────────────────┘   │
│                            │                            │
│   ┌────────────────────────▼────────────────────────┐   │
│   │                Module Services                  │   │
│   │ ┌──────────────┐ ┌────────────────┐ ┌─────────┐ │   │
│   │ │ File Manager │ │Process Manager │ │ Monitors│ │   │
│   │ └──────────────┘ └────────────────┘ └─────────┘ │   │
│   └────────────────────────┬────────────────────────┘   │
└────────────────────────────┼────────────────────────────┘
                             │ SSH (Port 22) / ZeroTier VPN
                             v
┌─────────────────────────────────────────────────────────┐
│              Raspberry Pi Server (Remote)               │
│                                                         │
│  - Linux Kernel & OpenSSH Server                        │
│  - Isolated User Homes (/home/<user>)                   │
│  - Samba Encrypted SMB Shares (/home/<user> & /home/shared)│
│  - Docker Container Runtime & systemd Services          │
│  - Linux Storage Quotas (quota -u)                      │
└─────────────────────────────────────────────────────────┘
```

---

## 2. Core Architecture & Layer Separation

### A. Presentation Layer (`ui/`)
- **CLI (`ui/cli/`)**: Provides an interactive terminal menu system with non-canonical instant keypress reading (`read_key_immediate()`).
- **GUI (`ui/gui/`)**: Decoupled presentation target designed to sit on top of `core::application` and `modules::*` without duplicating core business logic.

### B. Application Core (`core/`)
- **`application`**: Manages initialization, single-host configuration loading, first-run detection, session establishment, and configuration reset.
- **`configuration`**: Handles local persistent storage (`smartssh_config.cfg` in `%APPDATA%\SmartSSH\` on Windows or `~/.config/smartssh/` on Unix) of host binding parameters (`host_alias`, `host_address`, `username`, `port`, `identity_file`, `is_configured`, `custom_settings`).
- **`connection_manager`**: Initializes `active_session` (`establish_session()`), checks TCP port reachability (`test_connection()` via `Test-NetConnection` on Windows or `nc -z -w 3` on Unix), and launches interactive SSH TTY sessions (`start_interactive_shell()`).
- **`key_manager`**: Automates `ed25519` key pair generation (`ssh-keygen`), cross-platform public key deployment (`ssh-copy-id` on Unix or inline `ssh ... sh -c` on Windows), and remote Raspberry Pi user provisioning (`provision_remote_user()` via `create_user.sh` with inline fallback). Private keys remain strictly external local credentials.
- **`ssh_config`**: Interoperability parser and writer for OpenSSH configuration files (`~/.ssh/config`).
- **`system_operations`**: Queries remote disk space (`df -h /`) and quotas (`quota -u` with `du -sh` fallback), resolves Samba host aliases, and implements cross-platform Samba mounting/unmounting/opening (`get_mounted_samba_path()`, `mount_samba_share()`, `unmount_samba_share()`, `open_samba_share()`):
  - **Windows**: WinAPI `mpr` (`WNetAddConnection2A`, `WNetCancelConnection2A`, `WNetGetConnectionA`), automatic free drive letter selection (`M:` for Home, `S:` for Shared, fallback `Z:`–`E:`), `ERROR_SESSION_CREDENTIAL_CONFLICT` recovery, and `ShellExecuteA` (`shell32`, fallback to `explorer.exe` / UNC).
  - **macOS**: `osascript` (`mount volume "smb://..."`), `/Volumes/<share>` detection, `umount`, and `open`.
  - **Linux**: User-space GVFS via `gio mount` / `gio mount -u` (`/run/user/<uid>/gvfs/...`) and `xdg-open`.

### C. Feature Modules (`modules/`) & Utilities (`utils/`)
- **`file_manager`**: Network Storage Manager for Samba shares — opens and auto-mounts the user's private Home share (`<user>`) and controlled Shared share (`shared`) in the native OS file manager, prompts for Samba credentials when needed, and supports explicit Mount/Remount and Unmount operations.
- **`resource_monitor`**: Remote CPU/RAM utilization (`ps aux`, `free -h`), disk partition usage (`df -h`), and user storage quotas (`quota -u` / `du -sh`).
- **`process_manager`**: Service/container module compiled into `smart_ssh_modules` for inspecting Docker containers (`docker ps -a`) / systemd services (`systemctl`), retrieving logs (`docker logs --tail 50`), and controlling containers (`start`, `stop`, `restart`).
- **`installer` (`setup_wizard`, `host_wizard`, `feature_toggle`)**: Interactive 3-step first-run onboarding wizard including built-in Samba Home & Shared drive mounting.
- **`utils::exec`**: Cross-platform subprocess execution (`run_command()` via `_popen`/`popen`, `run_interactive()` via `std::system`, and `has_command()` via `where`/`which`).

---

## 3. Security Boundaries & Credential Isolation

1. **Private Key Isolation**: Private SSH keys (`id_ed25519_<host>`) are stored as external local files in the user's protected `.ssh` directory (`~/.ssh/`) with restricted permissions (`0600`). Private keys are **never** embedded in binary files, logged, or exposed in UI.
2. **Local vs Remote Data Separation**: Resetting client configuration explicitly removes the local binding file (`smartssh_config.cfg`) and resets local app state without modifying or deleting remote Raspberry Pi user data.
3. **Passwordless Authentication**: Passwordless SSH key pairs eliminate plain-text password storage in memory or configuration files.

---

## 4. Network Concurrency & Multi-Client Port Architecture

A critical architectural property of the SmartSSH server environment is concurrent multi-user handling over static ports:

1. **TCP 4-Tuple Demultiplexing**:
   Connections are uniquely indexed in the Linux kernel by $\{\text{Client IP}, \text{Client Port}, \text{Host IP}, \text{Host Port}\}$.
   Clients establish connections using ephemeral source ports (`49152–65535`), allowing multiple simultaneous clients to communicate with the host on port `22` (SSH) and port `445` (Samba) without socket contention.
2. **Daemon Concurrency & Process Isolation**:
   - **OpenSSH (`sshd`)**: Spawns an isolated child process via `fork()` per active connection. Sessions run under strictly separated POSIX user contexts (`UID`/`GID`) with privilege separation.
   - **Samba (`smbd`)**: Forks independent processes/threads for incoming SMB sessions, managing concurrent file access through opportunistic locks (*oplocks*).
3. **No Dynamic Port Pools Required**:
   Dynamic server port allocation is only needed for SSH reverse tunnels (`ssh -R`), which are not part of SmartSSH's architecture. Direct server-side service bindings handle multi-client load natively.

---

## 5. Testing & Verification Architecture

The project integrates GoogleTest (`smart-ssh-tests`) with an isolated **SSH Stub Environment (`tests::ssh_stub`)**:
- **32 Automated Tests across 11 Test Suites**: Validates functional modules, configuration resilience, regression scenarios, key management, and system/Samba operations (`ResolveSambaHostAndMountLookup`).
- **Deterministic Unit & Functional Testing**: Executes offline using mock responses for `df -h`, `docker ps`, `quota`, and `ls -la`.
- **Configuration & Regression Suites**: Verifies save, load, and reset cycles, handling of spaces in paths, non-standard ports, and Samba alias resolution.

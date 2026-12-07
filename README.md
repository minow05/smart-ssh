# SmartSSH

**Thesis Title (PL):** *Implementacja systemu zdalnego dostępu do zasobów na platformie Raspberry Pi*  
**Thesis Title (EN):** *Implementation of Remote Resource Access System on Raspberry Pi Platform*  

Cross-platform C++20 client application for secure remote file resource access, automatic Samba network drive mounting, POSIX disk quota monitoring, remote user provisioning, and ZeroTier P2P VPN encrypted connectivity on Raspberry Pi host servers.

![SmartSSH System Architecture](docs/images/smartssh_architecture_diagram.jpg)

---

## ✨ Key Features

- **Single-Host Binding & First-Run Setup Wizard**: Guides initial setup in 3 steps:
  1. **SSH Key Setup (`ed25519`)**: Generates a local key pair (`ssh-keygen`), deploys the public key, and optionally provisions a new remote Raspberry Pi user (`create_user.sh` with inline fallback).
  2. **Connection Verification**: Tests TCP reachability (`Test-NetConnection` on Windows, `nc` on Unix).
  3. **Built-in Samba Network Drive Mounting**: Automatically mounts the user's private Home share (`<username>`) and the shared drive (`shared`), reusing the Samba password if entered during provisioning.
- **Native OS Network Storage Manager (Samba/SMB)**:
  - **Windows**: Maps persistent drive letters (preferring `M:` for Home and `S:` for Shared) via WinAPI (`mpr` / `WNetAddConnection2A`, `WNetCancelConnection2A`, `WNetGetConnectionA`) and opens them via `ShellExecuteA` (`shell32`, with `explorer.exe` / UNC fallback).
  - **Linux**: Mounts/unmounts user-space GVFS shares via `gio mount` / `gio mount -u` and opens them via `xdg-open`.
  - **macOS**: Mounts/unmounts shares via `osascript` / `umount` and opens them via `open`.
- **Interactive SSH Shell & Resource Monitoring**: Launches direct TTY SSH sessions and queries remote CPU/RAM (`ps`, `free -h`), disk usage (`df -h`), and POSIX user quotas (`quota -u` with `du -sh` fallback).
- **Minimal Dependencies**: Standard C++20 library + OS native APIs (`mpr`, `shell32` on Windows; POSIX `termios`/`unistd` on Linux/macOS); GoogleTest (`v1.14.0`) fetched only for tests.

---

## 🛠️ How to Build

### Prerequisites
- **CMake** (v3.16 or newer)
- **C++20 Compiler**:
  - **Windows** *(primary development & verification environment)*: Visual Studio 2022 (MSVC / ClangCL)
  - **Linux**: GCC or Clang (`clang++`)
  - **macOS**: Apple Clang (`clang++`)

---

### Windows Build Instructions

#### Option A: PowerShell
```powershell
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release ; cmake --build build --config Release
```

#### Option B: Command Prompt (cmd.exe)
```cmd
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release
```

---

### Linux & macOS Build Instructions

```bash
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

*(Optional) Strip debug symbols on Linux/macOS:*
```bash
strip build/out/smart-ssh
```

---

## 📦 Executable Locations

After building, binaries are placed directly in the `build/out/` directory (configured via `CMAKE_RUNTIME_OUTPUT_DIRECTORY`):

- **Main Application**:
  - Windows: `build\out\smart-ssh.exe`
  - Linux / macOS: `build/out/smart-ssh`
- **GoogleTest Suite (32 Tests / 11 Suites)**:
  - Windows: `build\out\smart-ssh-tests.exe`
  - Linux / macOS: `build/out/smart-ssh-tests`

---

## 🧪 Running Unit & Regression Tests

To run the automated 32-test GoogleTest suite:

```powershell
# Windows
.\build\out\smart-ssh-tests.exe

# Linux / macOS
./build/out/smart-ssh-tests
```

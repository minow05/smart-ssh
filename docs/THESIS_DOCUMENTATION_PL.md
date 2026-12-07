# Dokumentacja Techniczna Pracy Inżynierskiej: System SmartSSH

**Tytuł pracy inżynierskiej:** *Projekt i implementacja zdalnego dostępu do prywatnych zasobów plikowych z wykorzystaniem platformy Raspberry Pi*  
**Kierunek / Specjalność:** Informatyka / Inżynieria Oprogramowania  
**Platforma docelowa:** Serwer Raspberry Pi (Raspberry Pi OS / Debian Linux) oraz Wieloplatformowy Klient (`smart-ssh`, główna weryfikacja w środowisku Windows)  
**Język i standard:** C++20 | CMake (3.16+) | MSVC / Clang / GCC | GoogleTest (v1.14.0)  
**Język dokumentu:** Polski  

---

## 1. Streszczenie i Wymagania Systemowe

**System Zdalnego Dostępu SmartSSH** to zintegrowana platforma klient-serwer przeznaczona do przekształcenia mikrokomputera Raspberry Pi w bezpieczne, prywatne centrum magazynowania danych, hosting kontenerów procesowych oraz monitor telemetryczny.

Architektura systemu obejmuje dwa główne środowiska wykonawcze:
1. **Środowisko Serwerowe (Platforma Raspberry Pi)**: Bezobsługowa instancja systemu Linux wyposażona w serwer OpenSSH, sieć P2P VPN ZeroTier, demon zasobów sieciowych Samba (SMB/CIFS), środowisko uruchomieniowe kontenerów Docker, system nadzoru usług systemd oraz mechanizm kwot dyskowych POSIX.
2. **Aplikacja Kliencka (`smart-ssh`)**: Wieloplatformowa aplikacja w języku C++20 działająca w oparciu o **Model Wiązania z Jednym Hostem (Single-Host Binding Model)**. Zapewnia jednolite, menu sterowane interfejsem CLI zarządzanie zdalnymi zasobami plikowymi, udziałami sieciowymi Samba, kontenerami Docker, usługami systemd oraz statystykami sprzętowymi z wykorzystaniem bezhasłowej autoryzacji SSH.

### Główne Cele i Zakres Systemu
* **Bezpieczny Zdalny Dostęp do Danych**: Szyfrowany zarząd plikami oraz współdzielenie zasobów SMB/CIFS w niebezpiecznych sieciach publicznych.
* **Model Wiązania z Jednym Hostem**: Wyeliminowanie chaotycznego zarządzania połączeniami poprzez bezpośrednie związanie aplikacji z serwerem Raspberry Pi podczas pierwszego uruchomienia i zapisanie stanu w `smartssh_config.cfg`.
* **Zero Trwałego Przechowywania Hasła**: Wykorzystanie kluczy asymetrycznych Ed25519, co całkowicie eliminuje przechowywanie jawnych haseł w plikach konfiguracyjnych lub pamięci podręcznej.
* **Wieloplatformowość**: Natywna kompilacja i działanie w systemach Windows, Linux oraz macOS z pojedynczego kodu źródłowego C++20.

---

## 2. Infrastruktura Serwerowa i Technologie Hosta (Raspberry Pi)

Infrastruktura serwerowa opiera się na wydajnych, standardowych usługach sieciowych i magazynowych wdrożonych w systemie Raspberry Pi OS.

![Architektura Systemu SmartSSH](images/smartssh_architecture_diagram.jpg)

```
┌─────────────────────────────────────────────────────────────────────────┐
│                      Platforma Serwerowa Raspberry Pi                   │
│                                                                         │
│   ┌──────────────────────┐    ┌─────────────────────────────────────┐   │
│   │   ZeroTier P2P VPN   │    │           Serwer OpenSSH            │   │
│   │ (ChaCha20-Poly1305)  │    │      (Port 22, Autoryzacja ed25519) │   │
│   └──────────┬───────────┘    └──────────────────┬──────────────────┘   │
│              │ Wirtualny Karta `zt0`             │ TTY / Wykonanie      │
│              ▼                                   ▼                      │
│   ┌─────────────────────────────────────────────────────────────────┐   │
│   │                          Jądro Linux                            │   │
│   │                (System Plików POSIX & Uprawnienia)              │   │
│   └───────┬─────────────────────────┬───────────────────────┬───────┘   │
│           │                         │                       │           │
│           ▼                         ▼                       ▼           │
│  ┌─────────────────┐       ┌─────────────────┐     ┌─────────────────┐  │
│  │ Izolacja Użytk. │       │ Samba SMB/CIFS  │     │ Srodowisko Docker│  │
│  │ /home/minow     │       │ Udziały Szyfr.  │     │ & Usługi systemd│  │
│  │ /home/rachel    │       │ /home/shared    │     │ Kontrola Procesu│  │
│  └─────────────────┘       └─────────────────┘     └─────────────────┘  │
└─────────────────────────────────────────────────────────────────────────┘
```

### 2.1 System Operacyjny i Usługi Bazowe
* **Raspberry Pi OS (Debian Linux)**: Zapewnia POSIX-ową izolację procesów, zarządzanie kontami użytkowników, kontrolę demona systemd oraz obsługę sprzętu.
* **Demon OpenSSH (`sshd`)**: Realizuje bezpieczne wykonywanie poleceń powłoki, transfer plików przez SFTP oraz alokację interaktywnych pseudoterminali TTY. Skonfigurowany na wymuszoną autoryzację kluczem publicznym (`PubkeyAuthentication yes`) oraz zablokowane logowanie konta root.

### 2.2 Wirtualna Sieć Prywatna (ZeroTier P2P VPN)
* **Szyfrowana Sieć Mesh Peer-to-Peer**: ZeroTier tworzy wirtualny przełącznik Ethernet warstwy 2 w oparciu o UDP/IP przy użyciu mechanizmów pokonywania NAT (STUN/TURN).
* **Protokoły Kryptograficzne**: Wszystkie pakiety przesyłane pomiędzy klientem `smart-ssh` a serwerem Raspberry Pi są szyfrowane end-to-end przy użyciu wymiany kluczy Curve25519 i algorytmu ChaCha20-Poly1305.
* **Izolacja Sieciowa**: Tworzy prywatną wirtualną kartę sieciową (`zt0`) ze stałym adresem IP (np. `10.147.19.x`), eliminując potrzebę przekierowywania portów na routerze oraz ekspozycji na publiczne adresy IP.

### 2.3 Architektura Magazynu Danych Samba (SMB/CIFS)
W celu umożliwienia bezszwowego montowania dysków sieciowych na komputerach klienckich, serwer Samba 4 został skonfigurowany z rygorystyczną izolacją katalogów:
* **Izolacja Katalogów Użytkowników**:
  * Użytkownik `minow`: Prywatny katalog domowy `/home/minow`.
  * Użytkownik `rachel`: Prywatny katalog domowy `/home/rachel`.
* **Współdzielony Magazyn Danych (Shared Storage)**:
  * Udział współdzielony `/home/shared` zlokalizowany jest bezpośrednio w gałęzi `/home` jako czysty katalog pamięci masowej (bez tworzenia odrębnego konta użytkownika `shared`).
  * Uprawnienia są zarządzane na poziomie POSIX (bit SGID `2775`/`2777` zapewniający automatyczne dziedziczenie grupy dla nowo tworzonych plików) oraz na poziomie serwera SMB (`valid users = minow rachel`), co uniezależnia pamięć wspólną od prywatnych katalogów domowych.
* **Wfragment Konfiguracji Samba (`/etc/samba/smb.conf`)**:
  ```ini
  [minow]
      path = /home/minow
      valid users = minow
      read only = no
      browsable = yes
      force create mode = 0600
      force directory mode = 0700

  [rachel]
      path = /home/rachel
      valid users = rachel
      read only = no
      browsable = yes
      force create mode = 0600
      force directory mode = 0700

  [shared]
      path = /home/shared
      valid users = minow rachel
      read only = no
      browsable = yes
      force create mode = 0664
      force directory mode = 0775
  ```

### 2.4 Konteneryzacja i Zarządzanie Systemem
* **Środowisko Uruchomieniowe Docker**: Odpowiada za kontenerowe mikrousługi na Raspberry Pi. Aplikacja kliencka umożliwia podgląd aktywnych kontenerów (`docker ps -a`), pobieranie logów (`docker logs`) oraz wykonywanie operacji cyklu życia (`docker start`, `stop`, `restart`).
* **Demon Inicjalizacji systemd & Autonomiczny Watchdog Usług (Self-Healing Watchdog)**: 
  * Monitoruje i nadzoruje kluczowe demony systemowe (`smbd`, `zerotier-one`, `dnsmasq`, `ssh`).
  * Wdrożono dedykowaną jednostkę startową `smartssh-startup-healthcheck.service` (`/etc/systemd/system/smartssh-startup-healthcheck.service`), która przy każdym uruchomieniu serwera (faza startowa `multi-user.target`) weryfikuje status krytycznych usług (`systemctl is-active`).
  * W razie wykrycia awarii którejkolwiek z usług (`smbd`, `zerotier-one`, `dnsmasq`), mechanizm podejmuje do 3 prób automatycznego restartu (`systemctl restart <service>`) z 2-sekundowym odstępem i walidacją przywrócenia sprawności, eliminując ryzyko przestoju serwera po restarcie sprzętowym.
* **Kwoty Dyskowe POSIX**: Limity pamięci masowej użytkowników są kontrolowane przez mechanizm kwot dyskowych Linuksa (`quota -u <username>`), co pozwala monitorować i ograniczać zużycie dysku.

### 2.5 Architektura Portów, Współbieżność Połączeń i Model Wielu Klientów

W architekturze systemu SmartSSH kluczowym zagadnieniem jest obsługa równoczesnych połączeń od wielu użytkowników bez konieczności dynamicznego przydzielania portów czy implementacji dedykowanej puli portów (*port pooling*).

#### 2.5.1 Identyfikacja Połączeń w Modelu TCP/IP (4-krotka Połączenia)
W protokole TCP pojedyncze logiczne połączenie sieciowe jest jednoznacznie identyfikowane przez **4-krotkę (4-tuple)** w nagłówkach pakietów IP i TCP:
$$\{\text{Źródłowy Adres IP},\, \text{Źródłowy Port Efemeryczny},\, \text{Docelowy Adres IP Serwera},\, \text{Docelowy Port Usługi}\}$$

* **Port Serwera (Docelowy)**: Usługi systemowe Raspberry Pi nasłuchują na stałych, dobrze znanych portach (OpenSSH: `22`, Samba: `445`). Gniazdo serwera znajduje się w stanie nasłuchiwania (`LISTEN`).
* **Port Klienta (Źródłowy)**: Podczas nawiązywania połączenia jądro systemu operacyjnego stacji klienckiej przydziela procesowi wolny port z puli portów efemerycznych (zgodnie z IANA: zakres `49152–65535`).
* **Brak Kolizji Portów**: Gdy dwaj różni użytkownicy (np. z adresów `10.147.19.11` i `10.147.19.12`) lub dwie niezależne instancje aplikacji łączą się równolegle z serwerem Raspberry Pi na port `22`, każde z tych połączeń tworzy unikalne gniazdo w tablicy stanu połączeń jądra Linuksa w stanie `ESTABLISHED`. Nie dochodzi do konfliktu portów po stronie serwera.

#### 2.5.2 Model Współbieżności Usług Serwera (OpenSSH i Samba)
1. **Wieloprocesowy Model OpenSSH (`sshd`)**:
   * Główny demon `sshd` działa z uprawnieniami administratora i oczekuje na pakiety `SYN`.
   * Po zaakceptowaniu połączenia funkcją systemową `accept()`, demon wywołuje `fork()`, tworząc odrębny proces potomny dedykowany wyłącznie tej konkretnej sesji sieciowej.
   * Proces potomny przeprowadza wymianę kluczy kryptograficznych, dokonuje obniżenia uprawnień (*privilege separation*) i po uwierzytelnieniu kluczem Ed25519 uruchamia powłokę użytkownika w kontekście jego `UID`/`GID`.
   * Dzięki temu sesje użytkowników są w pełni odizolowane procesowo i pamięciowo.

2. **Współbieżność Demona Samba (`smbd`)**:
   * Podobnie jak OpenSSH, demon `smbd` tworzy osobny proces lub wątek roboczy dla każdego nawiązanego połączenia SMB (port `445`).
   * Równoczesny dostęp do udziałów sieciowych jest synchronizowany przez mechanizmy blokad na poziomie jądra Linuksa oraz protokołu SMB (*opportunistic locks / oplocks*).

#### 2.5.3 Analiza Zasadności Dynamicznych Pul Portów
W trakcie projektowania systemu rozważano ewentualną konieczność dynamicznego zarządzania portami serwera. Wykazano, że:
* **Pula portów jest zbędna**: Dynamiczne porty po stronie serwera byłyby konieczne wyłącznie w przypadku tunelowania zwrotnego (*SSH Remote Port Forwarding*, flaga `-R`), w którym klienci rezerwują porty nasłuchujące po stronie serwera pod własne usługi. SmartSSH nie wykorzystuje mechanizmu `-R`, lecz bezpośrednie połączenia do usług serwerowych.
* **Skalowalność**: Standardowe demony Linuksa bez trudu obsługują dziesiątki równoległych połączeń. Ograniczeniem wydajnościowym na platformie Raspberry Pi jest pamięć RAM i czas procesora, a nie dostępność gniazd TCP na porcie `22` czy `445`.

---

## 3. Architektura Oprogramowania Klienckiego (`smart-ssh`)

Aplikacja kliencka została napisana w czystym standardzie C++20 w oparciu o wielowarstwową zdematerializowaną strukturę.

```
┌────────────────────────────────────────────────────────────────────────┐
│                        Rdzeń Klienta SmartSSH                          │
│                                                                        │
│   ┌────────────────────────────────────────────────────────────────┐   │
│   │                      Warstwa Prezentacji                       │   │
│   │  ┌──────────────────────────────────────────────────────────┐  │   │
│   │  │ CLI (`ui/cli/cli_app.cpp`, `ui/terminal.cpp`)            │  │   │
│   │  │ Menu ANSI | Natychmiastowe Klawisze | Auto-Czyszczenie   │  │   │
│   │  └────────────────────────────┬─────────────────────────────┘  │   │
│   └───────────────────────────────┼────────────────────────────────┘   │
│                                   │                                    │
│   ┌───────────────────────────────▼────────────────────────────────┐   │
│   │                        Rdzeń Aplikacji                         │   │
│   │  ┌───────────────────┐ ┌───────────────────┐ ┌───────────────┐  │   │
│   │  │    Application    │ │   Configuration   │ │ ConnectionMgr │  │   │
│   │  └───────────────────┘ └───────────────────┘ └───────────────┘  │   │
│   │  ┌───────────────────┐ ┌───────────────────┐ ┌───────────────┐  │   │
│   │  │    KeyManager     │ │     SSHConfig     │ │ SystemOps     │  │   │
│   │  └───────────────────┘ └───────────────────┘ └───────────────┘  │   │
│   └───────────────────────────────┬────────────────────────────────┘   │
│                                   │                                    │
│   ┌───────────────────────────────▼────────────────────────────────┐   │
│   │                       Moduły Funkcjonalne                      │   │
│   │  ┌───────────────────┐ ┌───────────────────┐ ┌───────────────┐  │   │
│   │  │    FileManager    │ │  ProcessManager   │ │ ResourceMon   │  │   │
│   │  └───────────────────┘ └───────────────────┘ └───────────────┘  │   │
│   └────────────────────────────────────────────────────────────────┘   │
└────────────────────────────────────────────────────────────────────────┘
```

### 3.1 Model Wiązania z Jednym Hostem (Single-Host Binding Model) i Kreator Konfiguracji
W przeciwieństwie do ogólnych menedżerów połączeń SSH, program `smart-ssh` realizuje dedykowany **Model Wiązania z Jednym Hostem**:
1. **Kreator Pierwszego Uruchomienia (`installer::setup_wizard`)**: Jeśli plik `smartssh_config.cfg` nie istnieje lub opcja `is_configured = false`, aplikacja uruchamia 3-etapowy, interaktywny kreator pobierający adres/IP serwera Raspberry Pi oraz nazwę użytkownika:
   - **Krok 1 – Autoryzacja kluczami SSH (`core::key_manager`)**: Kreator generuje lokalną parę kluczy `ed25519` (`ssh-keygen -t ed25519`, jeśli jeszcze nie istnieje) i wdraża klucz publiczny na serwer (`ssh-copy-id` na Unix lub bezpośrednie polecenie `ssh ... sh -c` na Windows). W razie niepowodzenia wdrożenia (np. brak konta na Raspberry Pi) proponuje automatyczne zdalne utworzenie użytkownika (`provision_remote_user()` z użyciem skryptu `create_user.sh` i zapasowym poleceniem inline).
   - **Krok 2 – Weryfikacja połączenia (`core::connection_manager`)**: Test osiągalności portu TCP (`Test-NetConnection` na Windows, `nc -z -w 3` na Unix).
   - **Krok 3 – Wbudowane montowanie udziałów sieciowych Samba (`core::system_operations`)**: Kreator bezpośrednio proponuje zamontowanie obu udziałów sieciowych — prywatnego katalogu domowego (`<username>`) oraz udziału współdzielonego (`shared`) — z automatycznym wykorzystaniem hasła podanego przy ewentualnym provisioningu użytkownika lub poświadczeń zapisanych w systemie operacyjnym.
2. **Trwała Konfiguracja Wiązania (`core::configuration` i `core::ssh_config`)**: Ustawienia zostają zapisane w lokalnym pliku `smartssh_config.cfg` (`%APPDATA%\SmartSSH\` w Windows lub `~/.config/smartssh/` w Linux/macOS) oraz zsynchronizowane ze standardowym plikiem OpenSSH `~/.ssh/config`. Każde kolejne uruchomienie programu automatycznie wczytuje zapisanego hosta bez pytania użytkownika.
3. **Reset Konfiguracji**: Użytkownik może zresetować stan aplikacji poprzez opcję **Settings → Reset Configuration & Re-run Setup Wizard**, co usuwa lokalny plik konfiguracyjny i uruchamia kreator ponownie bez jakiejkolwiek ingerencji w pliki na serwerze Raspberry Pi.

### 3.2 Warstwa Prezentacji (`ui/`)
* **`ui/terminal.cpp`**: Realizuje niekanoniczny, natychmiastowy odczyt klawiszy (`read_key_immediate()`) oraz maskowanie wpisywanych haseł (`prompt_password()`) w systemach POSIX (`termios`) i Windows (`_getch()`). Odpowiada za czyszczenie ekranu (`clear_screen()`) i obsługę kolorów ANSI.
* **`ui/menu.cpp`**: Generuje interaktywne menu konsolowe z kolorowaniem ANSI i obsługą akcji przekazywanych przez `std::function`.
* **`ui/cli/cli_app.cpp`**: Steruje główną pętlą aplikacji, wyświetla status połączenia (`ONLINE` / `OFFLINE`), obsługuje terminal SSH, menedżer udziałów Samba, monitor zasobów oraz menu ustawień (w tym podgląd konfiguracji, zdalne tworzenie nowych użytkowników i reset konfiguracji).

### 3.3 Warstwa Rdzenia Aplikacji (`core/`) i Narzędzi (`utils/`)
* **`core::application`**: Główny kontroler zarządzający inicjalizacją aplikacji, wczytaniem konfiguracji, detekcją pierwszego uruchomienia oraz resetem wiązania.
* **`core::configuration`**: Obsługuje zapis, odczyt i reset lokalnego pliku `smartssh_config.cfg` (`host_alias`, `host_address`, `username`, `port`, `identity_file`, `is_configured`, `custom_settings`).
* **`core::connection_manager`**: Inicjalizuje `active_session` (`establish_session()`), testuje dostępność portu TCP (`test_connection()`) i uruchamia interaktywną sesję TTY OpenSSH (`start_interactive_shell()`).
* **`core::key_manager`**: Automatyzuje listowanie i generowanie kluczy Ed25519, wieloplatformowe wdrażanie klucza publicznego (`deploy_public_key()`) oraz zdalny provisioning nowych kont (`provision_remote_user()`).
* **`core::ssh_config`**: Parser i generator standardowych plików konfiguracyjnych OpenSSH (`~/.ssh/config`).
* **`core::system_operations`**: Zapewnia zdalne zapytania dyskowe (`df -h /`, `quota -u` z fallbackiem `du -sh`), translację aliasów Samba (`resolve_samba_host()`) oraz wieloplatformowe wykrywanie, montowanie, odmontowywanie i otwieranie udziałów SMB (`get_mounted_samba_path()`, `mount_samba_share()`, `unmount_samba_share()`, `open_samba_share()`).
* **`utils::exec`**: Warstwa wykonywania podprocesów w tle z przechwytywaniem wyjścia (`run_command()` na bazie `_popen`/`popen`), uruchamiania interaktywnego (`run_interactive()`) oraz sprawdzania obecności narzędzi w `PATH` (`has_command()`).

### 3.4 Moduły Funkcjonalne (`modules/`)
* **`modules::file_manager`**: Menedżer pamięci sieciowej Samba (`Network Storage Manager`) — umożliwia otwieranie z automatycznym montowaniem prywatnego udziału użytkownika (`<username>`) i współdzielonego udziału (`shared`), ręczne montowanie/przemontowanie z podaniem hasła Samba lub poświadczeń OS oraz odmontowanie obu udziałów.
* **`modules::resource_monitor`**: Odczyt telemetryczny obciążenia CPU (`ps aux`), pamięci RAM (`free -h`), zużycia dysków (`df -h /`) oraz limitów kwot dyskowych POSIX (`quota -u`, z zapasowym `du -sh`).
* **`modules::process_manager`**: Moduł zarządzania usługami i kontenerami w bibliotece `smart_ssh_modules` — podgląd kontenerów Docker (`docker ps -a`, fallback `systemctl status`), odczyt ostatnich 50 linii logów (`docker logs --tail 50`) oraz sterowanie cyklem życia kontenerów (`start`, `stop`, `restart`).

---

## 4. Projekt Wieloplatformowy i Implementacja

Aplikacja `smart-ssh` została zaprojektowana jako przenośny kod w standardzie C++20 bez ciężkich zewnętrznych bibliotek w warstwie produkcyjnej (korzysta z STL oraz natywnych bibliotek systemowych: `mpr` i `shell32` na Windows oraz POSIX `termios`/`unistd` na Linux/macOS). Głównym środowiskiem wytwarzania, kompilacji i pełnej weryfikacji funkcjonalnej był system Windows, przy jednoczesnym odizolowaniu kodu zależnego od OS w warstwach abstrakcji dla Linuxa i macOS:

### 4.1 Abstrakcje Platformowe

| Komponent | Implementacja Windows | Implementacja Linux | Implementacja macOS |
| :--- | :--- | :--- | :--- |
| **Odczyt klawiszy / hasła** | `_getch()` z `<conio.h>` | `tcgetattr()` / `tcsetattr()` (`<termios.h>`) | `tcgetattr()` / `tcsetattr()` (`<termios.h>`) |
| **Test portu TCP** | PowerShell `Test-NetConnection` | `nc -z -w 3` | `nc -z -w 3` |
| **Wykonanie procesu** | `_popen()` / `_pclose()`, `where` | `popen()` / `pclose()`, `which` | `popen()` / `pclose()`, `which` |
| **Montowanie udziałów SMB** | WinAPI `mpr`: `WNetAddConnection2A` (`CONNECT_UPDATE_PROFILE`), automatyczny dobór litery dysku (`M:`/`S:`, dalej `Z:`–`E:`), obsługa `ERROR_SESSION_CREDENTIAL_CONFLICT` | GVFS w przestrzeni użytkownika: `gio mount smb://<host>/<share>` (`/run/user/<uid>/gvfs/...`) | AppleScript: `osascript -e 'mount volume "smb://..."'` (`/Volumes/<share>`) |
| **Odmontowywanie SMB** | `WNetCancelConnection2A` | `gio mount -u` | `umount` |
| **Otwieranie udziałów** | `ShellExecuteA` (`shell32`), fallback `explorer.exe` i ścieżka UNC (`\\<host>\<share>`) | `xdg-open` (ścieżka GVFS lub `smb://...`) | `open` (ścieżka `/Volumes/...` lub `smb://...`) |

### 4.2 Struktura Przenośna CMake
System budowania (CMake 3.16+) wykorzystuje celowe biblioteki statyczne (`smart_ssh_utils`, `smart_ssh_core`, `smart_ssh_ui`, `smart_ssh_installer`, `smart_ssh_modules`) linkowane do pojedynczego pliku wykonywalnego `smart-ssh`, z rygorystycznymi flagami ostrzeżeń (`/W4 /permissive-` w MSVC, `-Wall -Wextra -Wpedantic` w GCC/Clang) oraz opcjonalnym wsparciem `clang-tidy`.

---

## 5. Procedura Kompilacji Wersji Wydaniowej (Release)

Wszystkie pliki wynikowe są kierowane bezpośrednio do katalogu `out/` wewnątrz katalogu budowania (`CMAKE_RUNTIME_OUTPUT_DIRECTORY`).

### 5.1 Kompilacja w Systemie Windows
Przykładowe wywołanie w wierszu poleceń Visual Studio 2022 lub PowerShell przy użyciu narzędzi MSVC / ClangCL:

```powershell
# 1. Konfiguracja katalogu kompilacji Release
cmake -B build_release -S . -DCMAKE_BUILD_TYPE=Release

# 2. Kompilacja pliku wykonywalnego Release
cmake --build build_release --config Release

# 3. Ścieżka Wynikowa Pliku Executable:
# build_release\out\smart-ssh.exe
```

> [!NOTE]
> Plik `smart-ssh.exe` łączy statycznie wszystkie wewnętrzne moduły projektu (`smart_ssh_*`) oraz linkuje systemowe biblioteki Windows (`shell32`, `mpr`). Do uruchomienia testów GoogleTest używana jest współdzielona biblioteka uruchomieniowa CRT (`gtest_force_shared_crt ON`).

### 5.2 Kompilacja w Systemie Linux (Pojedynczy Binarny)
W systemach Debian / Ubuntu / Raspberry Pi OS:

```bash
# 1. Konfiguracja kompilacji Release z użyciem Clang / GCC
cmake -B build_release -S . -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++

# 2. Budowanie pliku wykonywalnego
cmake --build build_release --config Release

# 3. Usunięcie symboli debugowania (strip)
strip build_release/out/smart-ssh

# Ścieżka Wynikowa Pliku Executable:
# build_release/out/smart-ssh
```

### 5.3 Kompilacja w Systemie macOS (Pojedynczy Binarny)
W systemie macOS (Intel / Apple Silicon):

```bash
# 1. Konfiguracja kompilacji Release z użyciem Apple Clang
cmake -B build_release -S . -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++

# 2. Budowanie pliku wykonywalnego
cmake --build build_release --config Release

# 3. Usunięcie symboli debugowania (strip)
strip build_release/out/smart-ssh

# Ścieżka Wynikowa Pliku Executable:
# build_release/out/smart-ssh
```

---

## 6. Model Bezpieczeństwa i Izolacji Poświadczeń

1. **Klucze Asymetryczne Ed25519**: Tożsamość jest weryfikowana za pomocą 256-bitowych kluczy krzywych eliptycznych Edwardsa (Ed25519).
2. **Lokalny Magazyn Poświadczeń**: Klucze prywatne (`id_ed25519_<host>`) są przechowywane wyłącznie w chronionym katalogu `.ssh` użytkownika (`~/.ssh/`) z uprawnieniami `0600` (lub listami ACL w systemie Windows). Klucz prywatny nigdy nie trafia do pliku wykonywalnego ani nie jest przesyłany przez sieć.
3. **Izolacja Danych przy Resecie**: Reset lokalnego stanu klienta (`smartssh_config.cfg`) kasuje tylko lokalne parametry połączenia. Wszystkie pliki na Raspberry Pi, udziały Samba oraz kontenery Docker pozostają nienaruszone.
4. **Podwójna Warstwa Szyfrowania**: Szyfrowany tunel ZeroTier VPN (ChaCha20-Poly1305) + sesja OpenSSH SSHv2 (AES-GCM / ChaCha20-Poly1305).

---

## 7. Weryfikacja i Testy Automatyczne

Projekt zawiera automatyczne testy jednostkowe i regresyjne GoogleTest (`gtest`) połączone ze środowiskiem **Atrapy Serwera SSH (`tests::ssh_stub`)**:

```
[==========] Running 32 tests from 11 test suites.
[  PASSED  ] 32 tests.
```

### Podsumowanie Zestawu Testów (11 Pakietów Testowych, 32 Testy)
* **`FunctionalModuleTest` (4 testy)**: Weryfikacja monitoringu CPU/RAM, formatowania dysków, parsowania limitów kwot dyskowych POSIX oraz pełnego cyklu życia aplikacji.
* **`SSHStubEnvironmentTest` (5 testów)**: Symulacja odpowiedzi serwera SSH (stubbing) dla dysków, procesów Docker, kwot użytkowników oraz listowania plików.
* **`SmartSSHConfigurationTest` (1 test)**: Zapis, odczyt i reset pliku konfiguracyjnego.
* **`SmartSSHExecTest` (1 test)**: Wykonywanie poleceń w podprocesach.
* **`SmartSSHConfigTest` (1 test)**: Odizolowany parser i generator plików konfiguracji SSH.
* **`RegressionTest` (6 testów)**: Odporność na uszkodzone pliki konfiguracyjne, niestandardowe i graniczne numery portów, spacje w ścieżkach tożsamości, wielokrotne resety oraz translację aliasów na surowe adresy IP udziałów Samba.
* **`CoreUnitConfigurationTest` (3 testy)**: Domyślny stan, zapisywanie poprawnych danych i resetowanie konfiguracji.
* **`CoreUnitSSHConfigTest` (2 testy)**: Dodawanie, modyfikacja i wyszukiwanie wpisów SSH config.
* **`CoreUnitKeyManagerTest` (2 testy)**: Rozwiązywanie ścieżek katalogu `.ssh` i listowanie kluczy.
* **`CoreUnitSystemOperationsTest` (3 testy)**: Formatowanie komend sprawdzania dysku i kwot oraz rozwiązywanie hosta i wyszukiwanie zamontowanych udziałów Samba (`ResolveSambaHostAndMountLookup`).
* **`UtilsUnitExecTest` (4 testy)**: Wykonywanie poleceń powłoki, weryfikacja kodów wyjścia oraz obecności narzędzi systemowych.

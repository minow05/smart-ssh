#include "platform_autotype.hpp"
#include "utils/exec.hpp"
#include "utils/terminal.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <csignal>
#include <iostream>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace smart_ssh::daemon {

namespace {

std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string sanitize_slug(const std::string& input, std::size_t max_len = 48) {
    std::string out;
    bool prev_dash = false;
    for (char c : input) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) || c == '.' || c == '_') {
            out.push_back(static_cast<char>(std::tolower(uc)));
            prev_dash = false;
        } else if (!out.empty() && !prev_dash) {
            out.push_back('-');
            prev_dash = true;
        }
        if (out.size() >= max_len) break;
    }
    while (!out.empty() && out.back() == '-') {
        out.pop_back();
    }
    return out;
}

bool is_browser_process(const std::string& proc_lower) {
    return proc_lower == "chrome" || proc_lower == "msedge" || proc_lower == "firefox" ||
           proc_lower == "brave" || proc_lower == "opera" || proc_lower == "vivaldi" ||
           proc_lower == "safari" || proc_lower == "chromium";
}

std::string strip_browser_suffix(const std::string& title) {
    static const std::array<const char*, 8> kSuffixes = {
        " - Google Chrome",
        " - Microsoft Edge",
        " - Mozilla Firefox",
        " — Mozilla Firefox",
        " - Brave",
        " - Opera",
        " - Vivaldi",
        " - Chromium",
    };
    std::string trimmed = title;
    for (const char* suf : kSuffixes) {
        const std::string s(suf);
        if (trimmed.size() > s.size() &&
            trimmed.compare(trimmed.size() - s.size(), s.size(), s) == 0) {
            trimmed.erase(trimmed.size() - s.size());
            break;
        }
    }
    // If title has "Page · Site" or "Sign in - Site", keep the right-most concise segment if present
    for (const std::string& sep : {" - ", " | ", " — ", " · "}) {
        auto pos = trimmed.rfind(sep);
        if (pos != std::string::npos && pos + sep.size() < trimmed.size()) {
            std::string tail = trimmed.substr(pos + sep.size());
            if (tail.size() >= 2 && tail.size() <= 40) {
                return tail;
            }
        }
    }
    return trimmed;
}

#ifdef _WIN32

struct password_prompt_state {
    HWND edit_ctrl{nullptr};
    bool submitted{false};
    bool done{false};
    scoped_secret* out_secret{nullptr};
};

constexpr int kEditId = 101;
constexpr int kOkBtnId = 102;
constexpr int kCancelBtnId = 103;
WNDPROC g_orig_edit_proc = nullptr;

LRESULT CALLBACK edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYDOWN) {
        if (wp == VK_RETURN) {
            SendMessageA(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(kOkBtnId, BN_CLICKED), 0);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            SendMessageA(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(kCancelBtnId, BN_CLICKED), 0);
            return 0;
        }
    }
    return CallWindowProcA(g_orig_edit_proc, hwnd, msg, wp, lp);
}

LRESULT CALLBACK prompt_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* state = reinterpret_cast<password_prompt_state*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            if (id == kOkBtnId && state != nullptr) {
                int len = GetWindowTextLengthA(state->edit_ctrl);
                if (len > 0 && state->out_secret != nullptr) {
                    std::string buf(static_cast<std::size_t>(len) + 1, '\0');
                    int copied = GetWindowTextA(state->edit_ctrl, buf.data(), len + 1);
                    buf.resize(static_cast<std::size_t>(copied));
                    state->out_secret->value = std::move(buf);
                }
                SetWindowTextA(state->edit_ctrl, "");
                state->submitted = true;
                state->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == kCancelBtnId && state != nullptr) {
                SetWindowTextA(state->edit_ctrl, "");
                state->submitted = false;
                state->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (state != nullptr) {
                SetWindowTextA(state->edit_ctrl, "");
                state->submitted = false;
                state->done = true;
            }
            DestroyWindow(hwnd);
            return 0;
        default:
            break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

void wait_for_modifiers_released() {
    for (int i = 0; i < 40; ++i) {
        bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        if (!ctrl && !shift && !alt) break;
        Sleep(25);
    }
}

#else

volatile std::sig_atomic_t g_stop_daemon = 0;
void handle_posix_signal(int) {
    g_stop_daemon = 1;
}

#endif // _WIN32

} // namespace

std::string normalize_app_id(const std::string& process_name, const std::string& window_title) {
    std::string proc = to_lower_ascii(process_name);
    // Strip path if present
    auto slash = proc.find_last_of("/\\");
    if (slash != std::string::npos) {
        proc = proc.substr(slash + 1);
    }
    if (proc.size() > 4 && proc.compare(proc.size() - 4, 4, ".exe") == 0) {
        proc.erase(proc.size() - 4);
    }

    std::string proc_slug = sanitize_slug(proc, 24);
    if (proc_slug.empty()) proc_slug = "app";

    if (is_browser_process(proc_slug) && !window_title.empty()) {
        std::string site_slug = sanitize_slug(strip_browser_suffix(window_title), 40);
        if (!site_slug.empty()) {
            return proc_slug + ":" + site_slug;
        }
    }

    return proc_slug;
}

active_window_info capture_active_window() {
    active_window_info info;
#ifdef _WIN32
    HWND hwnd = GetForegroundWindow();
    info.native_handle = reinterpret_cast<std::uintptr_t>(hwnd);
    if (hwnd != nullptr) {
        std::array<char, 512> title_buf{};
        int len = GetWindowTextA(hwnd, title_buf.data(), static_cast<int>(title_buf.size()));
        if (len > 0) {
            info.window_title.assign(title_buf.data(), static_cast<std::size_t>(len));
        }

        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != 0) {
            HANDLE hproc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (hproc != nullptr) {
                std::array<char, MAX_PATH> path_buf{};
                DWORD size = static_cast<DWORD>(path_buf.size());
                if (QueryFullProcessImageNameA(hproc, 0, path_buf.data(), &size)) {
                    info.process_name.assign(path_buf.data(), size);
                }
                CloseHandle(hproc);
            }
        }
    }
#elif defined(__APPLE__)
    auto proc_res = utils::run_command("osascript -e 'tell application \"System Events\" to get name of first application process whose frontmost is true'");
    if (proc_res.exit_code == 0) {
        info.process_name = proc_res.stdout_str;
        while (!info.process_name.empty() && (info.process_name.back() == '\n' || info.process_name.back() == '\r')) {
            info.process_name.pop_back();
        }
    }
    auto title_res = utils::run_command("osascript -e 'tell application \"System Events\" to tell (first application process whose frontmost is true) to get name of front window'");
    if (title_res.exit_code == 0) {
        info.window_title = title_res.stdout_str;
        while (!info.window_title.empty() && (info.window_title.back() == '\n' || info.window_title.back() == '\r')) {
            info.window_title.pop_back();
        }
    }
#else
    if (utils::has_command("xdotool")) {
        auto title_res = utils::run_command("xdotool getactivewindow getwindowname");
        if (title_res.exit_code == 0) {
            info.window_title = title_res.stdout_str;
            while (!info.window_title.empty() && (info.window_title.back() == '\n' || info.window_title.back() == '\r')) {
                info.window_title.pop_back();
            }
        }
        auto pid_res = utils::run_command("xdotool getactivewindow getwindowpid");
        if (pid_res.exit_code == 0 && !pid_res.stdout_str.empty()) {
            std::string pid = pid_res.stdout_str;
            while (!pid.empty() && !std::isdigit(static_cast<unsigned char>(pid.back()))) pid.pop_back();
            auto comm_res = utils::run_command("cat /proc/" + pid + "/comm");
            if (comm_res.exit_code == 0) {
                info.process_name = comm_res.stdout_str;
                while (!info.process_name.empty() && (info.process_name.back() == '\n' || info.process_name.back() == '\r')) {
                    info.process_name.pop_back();
                }
            }
        }
    }
#endif
    info.app_id = normalize_app_id(info.process_name, info.window_title);
    return info;
}

bool prompt_master_password_secure(const std::string& app_id, scoped_secret& out_password) {
#ifdef _WIN32
    static constexpr const char* kClassName = "SmartSSHVaultPromptWnd";
    HINSTANCE hinst = GetModuleHandleA(nullptr);

    WNDCLASSA wc{};
    wc.lpfnWndProc = prompt_wnd_proc;
    wc.hInstance = hinst;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    RegisterClassA(&wc);

    const int width = 380;
    const int height = 155;
    const int x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
    const int y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;

    HWND hwnd = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kClassName,
        "SmartSSH 2.0 — Ephemeral Vault Unlock",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, width, height,
        nullptr, nullptr, hinst, nullptr);
    if (!hwnd) return false;

    password_prompt_state state;
    state.out_secret = &out_password;
    SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));

    std::string label_text = "Master Password for: " + app_id;
    CreateWindowExA(0, "STATIC", label_text.c_str(),
                    WS_CHILD | WS_VISIBLE | SS_LEFT,
                    16, 14, width - 40, 20, hwnd, nullptr, hinst, nullptr);

    state.edit_ctrl = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "",
        WS_CHILD | WS_VISIBLE | ES_PASSWORD | ES_AUTOHSCROLL,
        16, 40, width - 44, 26, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditId)), hinst, nullptr);

    g_orig_edit_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrA(state.edit_ctrl, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(edit_subclass_proc)));

    CreateWindowExA(0, "BUTTON", "Unlock & Fill",
                    WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                    width - 210, 78, 95, 28, hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kOkBtnId)), hinst, nullptr);

    CreateWindowExA(0, "BUTTON", "Cancel",
                    WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                    width - 108, 78, 80, 28, hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCancelBtnId)), hinst, nullptr);

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(state.edit_ctrl);

    MSG msg{};
    while (!state.done && GetMessageA(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    return state.submitted && !out_password.value.empty();
#elif defined(__APPLE__)
    auto res = utils::run_command(
        "osascript -e 'text returned of (display dialog \"Master Password for " + app_id +
        ":\" default answer \"\" with hidden answer with title \"SmartSSH 2.0 Vault\")'");
    if (res.exit_code == 0) {
        while (!res.stdout_str.empty() && (res.stdout_str.back() == '\n' || res.stdout_str.back() == '\r')) {
            res.stdout_str.pop_back();
        }
        out_password.value = std::move(res.stdout_str);
        return !out_password.value.empty();
    }
    return false;
#else
    if (utils::has_command("zenity")) {
        auto res = utils::run_command("zenity --password --title=\"SmartSSH Vault (" + app_id + ")\"");
        if (res.exit_code == 0) {
            while (!res.stdout_str.empty() && (res.stdout_str.back() == '\n' || res.stdout_str.back() == '\r')) {
                res.stdout_str.pop_back();
            }
            out_password.value = std::move(res.stdout_str);
            return !out_password.value.empty();
        }
        return false;
    }
    out_password.value = ui::prompt_password("Master Password for " + app_id);
    return !out_password.value.empty();
#endif
}

bool autotype_secret(const std::string& secret, const active_window_info& target_window) {
    if (secret.empty()) return false;

#ifdef _WIN32
    if (target_window.native_handle != 0) {
        HWND target_hwnd = reinterpret_cast<HWND>(target_window.native_handle);
        if (IsWindow(target_hwnd)) {
            SetForegroundWindow(target_hwnd);
        }
    }
    wait_for_modifiers_released();
    Sleep(80);

    std::vector<INPUT> inputs;
    inputs.reserve(secret.size() * 2);
    for (unsigned char ch : secret) {
        INPUT down{};
        down.type = INPUT_KEYBOARD;
        down.ki.wScan = static_cast<WORD>(ch);
        down.ki.dwFlags = KEYEVENTF_UNICODE;
        inputs.push_back(down);

        INPUT up = down;
        up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        inputs.push_back(up);
    }

    UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    return sent == inputs.size();
#elif defined(__APPLE__)
    (void)target_window;
    std::string escaped;
    for (char c : secret) {
        if (c == '\"' || c == '\\') escaped.push_back('\\');
        escaped.push_back(c);
    }
    scoped_secret cmd("osascript -e 'tell application \"System Events\" to keystroke \"" + escaped + "\"'");
    utils::secure_zero(escaped);
    return utils::run_command(cmd.value).exit_code == 0;
#else
    (void)target_window;
    if (utils::has_command("xdotool")) {
        auto res = utils::run_command_with_stdin("xdotool type --clearmodifiers --delay 12 --file -", secret);
        return res.exit_code == 0;
    }
    return false;
#endif
}

int run_global_hotkey_loop(const std::function<void()>& on_trigger) {
#ifdef _WIN32
    constexpr int kHotkeyId = 1;
    if (!RegisterHotKey(nullptr, kHotkeyId, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'L')) {
        std::cerr << "[smart-ssh daemon] Failed to register global hotkey Ctrl+Shift+L (already in use?).\n";
        return 1;
    }

    std::cout << "[smart-ssh daemon] Listening for global hotkey Ctrl+Shift+L (ephemeral SSH vault mode)...\n";

    MSG msg{};
    while (GetMessageA(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_HOTKEY && msg.wParam == kHotkeyId) {
            on_trigger();
        }
    }

    UnregisterHotKey(nullptr, kHotkeyId);
    return 0;
#else
    (void)on_trigger;
    std::signal(SIGINT, handle_posix_signal);
    std::signal(SIGTERM, handle_posix_signal);
    std::cout << "[smart-ssh daemon] Running on POSIX. Bind your desktop shortcut (e.g. Ctrl+Shift+L) to:\n"
              << "  smartssh-setup --pull\n";
    while (!g_stop_daemon) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    return 0;
#endif
}

} // namespace smart_ssh::daemon

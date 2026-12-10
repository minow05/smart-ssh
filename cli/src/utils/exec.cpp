#include "exec.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define POPEN _popen
#define PCLOSE _pclose
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#define POPEN popen
#define PCLOSE pclose
#endif

namespace smart_ssh::utils {

exec_result run_command(const std::string& command) {
    exec_result result;
    if (command.empty()) {
        result.exit_code = -1;
        result.stderr_str = "Empty command string.";
        return result;
    }

    std::array<char, 256> buffer{};
    std::string full_cmd = command + " 2>&1";

    FILE* pipe = POPEN(full_cmd.c_str(), "r");
    if (!pipe) {
        result.exit_code = -1;
        result.stderr_str = "Failed to open process pipe.";
        return result;
    }

    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result.stdout_str += buffer.data();
    }

    result.exit_code = PCLOSE(pipe);
    return result;
}

exec_result run_command_with_stdin(const std::string& command, const std::string& stdin_data) {
    exec_result result;
    if (command.empty()) {
        result.exit_code = -1;
        result.stderr_str = "Empty command string.";
        return result;
    }

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;

    HANDLE stdin_read = nullptr;
    HANDLE stdin_write = nullptr;
    HANDLE stdout_read = nullptr;
    HANDLE stdout_write = nullptr;

    if (!CreatePipe(&stdin_read, &stdin_write, &sa, 0) ||
        !CreatePipe(&stdout_read, &stdout_write, &sa, 0)) {
        result.stderr_str = "Failed to create OS pipes.";
        if (stdin_read) CloseHandle(stdin_read);
        if (stdin_write) CloseHandle(stdin_write);
        if (stdout_read) CloseHandle(stdout_read);
        if (stdout_write) CloseHandle(stdout_write);
        return result;
    }

    SetHandleInformation(stdin_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(stdout_read, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si{};
    si.cb = sizeof(STARTUPINFOA);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = stdin_read;
    si.hStdOutput = stdout_write;
    si.hStdError = stdout_write;

    PROCESS_INFORMATION pi{};
    std::string cmd_line = "cmd.exe /C " + command;
    std::vector<char> mutable_cmd(cmd_line.begin(), cmd_line.end());
    mutable_cmd.push_back('\0');

    BOOL created = CreateProcessA(
        nullptr,
        mutable_cmd.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi);

    CloseHandle(stdin_read);
    CloseHandle(stdout_write);

    if (!created) {
        CloseHandle(stdin_write);
        CloseHandle(stdout_read);
        result.stderr_str = "CreateProcessA failed.";
        return result;
    }

    if (!stdin_data.empty()) {
        DWORD total_written = 0;
        const auto total_size = static_cast<DWORD>(stdin_data.size());
        while (total_written < total_size) {
            DWORD written = 0;
            if (!WriteFile(stdin_write, stdin_data.data() + total_written, total_size - total_written, &written, nullptr) || written == 0) {
                break;
            }
            total_written += written;
        }
    }
    CloseHandle(stdin_write);

    std::array<char, 512> buf{};
    DWORD bytes_read = 0;
    while (ReadFile(stdout_read, buf.data(), static_cast<DWORD>(buf.size()), &bytes_read, nullptr) && bytes_read > 0) {
        result.stdout_str.append(buf.data(), bytes_read);
    }
    CloseHandle(stdout_read);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    result.exit_code = static_cast<int>(exit_code);

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return result;
#else
    int stdin_pipe[2]{-1, -1};
    int stdout_pipe[2]{-1, -1};
    if (pipe(stdin_pipe) != 0 || pipe(stdout_pipe) != 0) {
        result.stderr_str = "Failed to create POSIX pipes.";
        return result;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        result.stderr_str = "fork() failed.";
        return result;
    }

    if (pid == 0) {
        dup2(stdin_pipe[0], STDIN_FILENO);
        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stdout_pipe[1], STDERR_FILENO);
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        execl("/bin/sh", "sh", "-c", command.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }

    close(stdin_pipe[0]);
    close(stdout_pipe[1]);

    if (!stdin_data.empty()) {
        size_t total_written = 0;
        while (total_written < stdin_data.size()) {
            ssize_t w = write(stdin_pipe[1], stdin_data.data() + total_written, stdin_data.size() - total_written);
            if (w <= 0) break;
            total_written += static_cast<size_t>(w);
        }
    }
    close(stdin_pipe[1]);

    std::array<char, 512> buf{};
    ssize_t n = 0;
    while ((n = read(stdout_pipe[0], buf.data(), buf.size())) > 0) {
        result.stdout_str.append(buf.data(), static_cast<size_t>(n));
    }
    close(stdout_pipe[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    } else {
        result.exit_code = -1;
    }
    return result;
#endif
}

int run_interactive(const std::string& command) {
    return std::system(command.c_str());
}

bool has_command(const std::string& cmd_name) {
#ifdef _WIN32
    std::string check_cmd = "where " + cmd_name + " >nul 2>&1";
#else
    std::string check_cmd = "which " + cmd_name + " >/dev/null 2>&1";
#endif
    return (std::system(check_cmd.c_str()) == 0);
}

void secure_zero(std::string& secret) {
    if (secret.empty()) return;
#ifdef _WIN32
    SecureZeroMemory(secret.data(), secret.size());
#else
    volatile char* ptr = secret.data();
    for (size_t i = 0; i < secret.size(); ++i) {
        ptr[i] = 0;
    }
#endif
    secret.clear();
}

} // namespace smart_ssh::utils

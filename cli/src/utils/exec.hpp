#pragma once

#include <string>

namespace smart_ssh::utils {

struct exec_result {
    int exit_code{-1};
    std::string stdout_str;
    std::string stderr_str;
};

// Execute command in background and capture stdout/stderr output
exec_result run_command(const std::string& command);

// Execute command passing stdin_data directly through an OS pipe (never via shell args or temp files)
exec_result run_command_with_stdin(const std::string& command, const std::string& stdin_data);

// Execute interactive command with direct TTY terminal passthrough
int run_interactive(const std::string& command);

// Check if a system CLI command is available in PATH
bool has_command(const std::string& cmd_name);

// Securely zero a sensitive string buffer in memory
void secure_zero(std::string& secret);

} // namespace smart_ssh::utils

#include "ProcessHelper.h"
#include <iostream>
#include <vector>

bool ProcessHelper::CreateSuspendedProcess(const std::string& exePath, const std::string& workDir, PROCESS_INFORMATION& pi) {
    STARTUPINFOA si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    // Create process in suspended state
    if (!CreateProcessA(
        exePath.c_str(),
        NULL,
        NULL,
        NULL,
        FALSE,
        CREATE_SUSPENDED,
        NULL,
        workDir.c_str(), // Starting directory
        &si,
        &pi
    )) {
        std::cerr << "Failed to create process: " << GetLastError() << std::endl;
        return false;
    }
    return true;
}

bool ProcessHelper::CreateSuspendedProcessWithArgs(const std::string& exePath,
                                                    const std::string& extraArgs,
                                                    const std::string& workDir,
                                                    PROCESS_INFORMATION& pi) {
    STARTUPINFOA si; ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));
    // Windows wants a mutable char* in lpCommandLine. Also, CreateProcessA
    // treats argv[0] as the first token of lpCommandLine, so we must quote
    // the exe path and concatenate the extra args.
    std::string cmd = "\"" + exePath + "\"";
    if (!extraArgs.empty()) { cmd += " "; cmd += extraArgs; }
    std::vector<char> cmdBuf(cmd.begin(), cmd.end()); cmdBuf.push_back('\0');
    if (!CreateProcessA(exePath.c_str(), cmdBuf.data(), NULL, NULL, FALSE,
                        CREATE_SUSPENDED, NULL, workDir.c_str(), &si, &pi)) {
        std::cerr << "Failed to create process (args): " << GetLastError() << std::endl;
        return false;
    }
    return true;
}

bool ProcessHelper::ResumeProcess(const PROCESS_INFORMATION& pi) {
    if (ResumeThread(pi.hThread) == (DWORD)-1) {
        std::cerr << "Failed to resume thread: " << GetLastError() << std::endl;
        return false;
    }
    return true;
}

bool ProcessHelper::TerminateProcessIfRunning(const PROCESS_INFORMATION& pi) {
    if (pi.hProcess != NULL) {
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return true;
    }
    return false;
}

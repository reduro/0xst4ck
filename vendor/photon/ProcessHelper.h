#pragma once
#include <windows.h>
#include <string>

class ProcessHelper {
public:
    static bool CreateSuspendedProcess(const std::string& exePath, const std::string& workDir, PROCESS_INFORMATION& pi);
    static bool CreateSuspendedProcessWithArgs(const std::string& exePath, const std::string& extraArgs,
                                               const std::string& workDir, PROCESS_INFORMATION& pi);
    static bool ResumeProcess(const PROCESS_INFORMATION& pi);
    static bool TerminateProcessIfRunning(const PROCESS_INFORMATION& pi);
};

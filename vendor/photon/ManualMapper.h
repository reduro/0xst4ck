#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct MANUAL_MAPPING_DATA {
    LPVOID pLoadLibraryA;
    LPVOID pGetProcAddress;
    HINSTANCE hMod;
    LPVOID pBase;
};

class ManualMapper {
public:
    static bool Inject(HANDLE hProcess, const std::string& dllPath);

private:
    static bool ReadFileToVector(const std::string& filePath, std::vector<BYTE>& buffer);
    static void __stdcall Shellcode(MANUAL_MAPPING_DATA* pData);
    static DWORD __stdcall ShellcodeEnd();
};

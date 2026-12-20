#include "ManualMapper.h"
#include <iostream>
#include <fstream>

bool ManualMapper::ReadFileToVector(const std::string& filePath, std::vector<BYTE>& buffer) {
    std::ifstream file(filePath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        std::cerr << "Failed to open file: " << filePath << std::endl;
        return false;
    }

    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    buffer.resize(size);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), size)) {
        std::cerr << "Failed to read file: " << filePath << std::endl;
        return false;
    }

    return true;
}

// Définitions de pointeurs de fonctions pour le shellcode
using f_LoadLibraryA = HMODULE(WINAPI*)(const char* lpLibFileName);
using f_GetProcAddress = FARPROC(WINAPI*)(HMODULE hModule, const char* lpProcName);
using f_DLL_ENTRY_POINT = BOOL(WINAPI*)(void* hDll, DWORD dwReason, void* pReserved);

// Le shellcode exécuté dans le processus cible
void __stdcall ManualMapper::Shellcode(MANUAL_MAPPING_DATA* pData) {
    if (!pData) return;

    BYTE* pBase = reinterpret_cast<BYTE*>(pData->pBase);
    auto* pOpt = &reinterpret_cast<IMAGE_NT_HEADERS*>(pBase + reinterpret_cast<IMAGE_DOS_HEADER*>(pBase)->e_lfanew)->OptionalHeader;

    f_LoadLibraryA _LoadLibraryA = reinterpret_cast<f_LoadLibraryA>(pData->pLoadLibraryA);
    f_GetProcAddress _GetProcAddress = reinterpret_cast<f_GetProcAddress>(pData->pGetProcAddress);
    f_DLL_ENTRY_POINT _DllMain = reinterpret_cast<f_DLL_ENTRY_POINT>(pBase + pOpt->AddressOfEntryPoint);

    // 1. Relocations
    BYTE* LocationDelta = pBase - pOpt->ImageBase;
    if (LocationDelta) {
        if (pOpt->DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size) {
            auto* pRelocData = reinterpret_cast<IMAGE_BASE_RELOCATION*>(pBase + pOpt->DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress);
            while (pRelocData->VirtualAddress) {
                UINT AmountOfEntries = (pRelocData->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(WORD);
                WORD* pRelativeInfo = reinterpret_cast<WORD*>(pRelocData + 1);
                for (UINT i = 0; i != AmountOfEntries; ++i, ++pRelativeInfo) {
                    if ((*pRelativeInfo >> 12) == IMAGE_REL_BASED_DIR64) {
                        UINT_PTR* pPatch = reinterpret_cast<UINT_PTR*>(pBase + pRelocData->VirtualAddress + ((*pRelativeInfo) & 0xFFF));
                        *pPatch += reinterpret_cast<UINT_PTR>(LocationDelta);
                    }
                }
                pRelocData = reinterpret_cast<IMAGE_BASE_RELOCATION*>(reinterpret_cast<BYTE*>(pRelocData) + pRelocData->SizeOfBlock);
            }
        }
    }

    // 2. Imports
    if (pOpt->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size) {
        auto* pImportDescr = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(pBase + pOpt->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
        while (pImportDescr->Name) {
            char* szMod = reinterpret_cast<char*>(pBase + pImportDescr->Name);
            HINSTANCE hDll = _LoadLibraryA(szMod);
            ULONG_PTR* pThunkRef = reinterpret_cast<ULONG_PTR*>(pBase + pImportDescr->OriginalFirstThunk);
            ULONG_PTR* pFuncRef = reinterpret_cast<ULONG_PTR*>(pBase + pImportDescr->FirstThunk);
            if (!pThunkRef) pThunkRef = pFuncRef;

            for (; *pThunkRef; ++pThunkRef, ++pFuncRef) {
                if (IMAGE_SNAP_BY_ORDINAL(*pThunkRef)) {
                    *pFuncRef = reinterpret_cast<ULONG_PTR>(_GetProcAddress(hDll, reinterpret_cast<char*>(*pThunkRef & 0xFFFF)));
                } else {
                    auto* pImport = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(pBase + (*pThunkRef));
                    *pFuncRef = reinterpret_cast<ULONG_PTR>(_GetProcAddress(hDll, pImport->Name));
                }
            }
            ++pImportDescr;
        }
    }

    // 3. Exécution du DllMain
    if (pOpt->AddressOfEntryPoint) {
        _DllMain(pBase, DLL_PROCESS_ATTACH, nullptr);
    }
}
DWORD __stdcall ManualMapper::ShellcodeEnd() { return 0; }

bool ManualMapper::Inject(HANDLE hProcess, const std::string& dllPath) {
    // We switch to standard LoadLibrary injection because Manual Mapping does not 
    // support C++ Exception Tables (SEH) or proper CRT initialization, causing 
    // Unity/BepInEx to crash when LuxonServer tries to start up.
    
    // Get full path of the DLL
    char fullPath[MAX_PATH];
    if (!GetFullPathNameA(dllPath.c_str(), MAX_PATH, fullPath, nullptr)) {
        return false;
    }
    std::string path(fullPath);

    LPVOID pTargetData = VirtualAllocEx(hProcess, nullptr, path.length() + 1, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!pTargetData) return false;

    if (!WriteProcessMemory(hProcess, pTargetData, path.c_str(), path.length() + 1, nullptr)) {
        VirtualFreeEx(hProcess, pTargetData, 0, MEM_RELEASE);
        return false;
    }

    LPVOID pLoadLibrary = (LPVOID)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA");
    if (!pLoadLibrary) {
        VirtualFreeEx(hProcess, pTargetData, 0, MEM_RELEASE);
        return false;
    }

    HANDLE hThread = CreateRemoteThread(hProcess, nullptr, 0, (LPTHREAD_START_ROUTINE)pLoadLibrary, pTargetData, 0, nullptr);
    if (!hThread) {
        VirtualFreeEx(hProcess, pTargetData, 0, MEM_RELEASE);
        return false;
    }

    WaitForSingleObject(hThread, INFINITE);
    
    // Clean up allocated path string
    VirtualFreeEx(hProcess, pTargetData, 0, MEM_RELEASE);
    CloseHandle(hThread);

    return true;
}

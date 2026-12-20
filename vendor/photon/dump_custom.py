"""
Dump the unpacked Custom.dll module out of a running Mimic Party process.

Usage:
    1) Launch Mimic Party normally. Wait ~15-20s so Custom.dll finishes
       decrypting its .ofme2 section in memory.
    2) In another terminal, run:  python dump_custom.py
    3) Two files land next to this script:
         custom_unpacked.bin   - raw memory image of the loaded module
         custom_strings.txt    - filtered ASCII/UTF-16 strings of interest

Notes:
    - Must run as the same user that launched the game (or as admin).
    - Reads memory only. Does not attach a debugger, does not write.
"""

import ctypes
import ctypes.wintypes as wt
import os
import re
import sys

TARGET_EXE = "Mimic Party.exe"
TARGET_MOD = "Custom.dll"

PROCESS_QUERY_INFORMATION = 0x0400
PROCESS_VM_READ = 0x0010
TH32CS_SNAPPROCESS = 0x00000002
TH32CS_SNAPMODULE   = 0x00000008
TH32CS_SNAPMODULE32 = 0x00000010

k32 = ctypes.WinDLL("kernel32", use_last_error=True)

class PROCESSENTRY32(ctypes.Structure):
    _fields_ = [
        ("dwSize", wt.DWORD), ("cntUsage", wt.DWORD),
        ("th32ProcessID", wt.DWORD), ("th32DefaultHeapID", ctypes.c_void_p),
        ("th32ModuleID", wt.DWORD), ("cntThreads", wt.DWORD),
        ("th32ParentProcessID", wt.DWORD), ("pcPriClassBase", wt.LONG),
        ("dwFlags", wt.DWORD), ("szExeFile", ctypes.c_char * 260),
    ]

class MODULEENTRY32(ctypes.Structure):
    _fields_ = [
        ("dwSize", wt.DWORD), ("th32ModuleID", wt.DWORD),
        ("th32ProcessID", wt.DWORD), ("GlblcntUsage", wt.DWORD),
        ("ProccntUsage", wt.DWORD), ("modBaseAddr", ctypes.c_void_p),
        ("modBaseSize", wt.DWORD), ("hModule", wt.HMODULE),
        ("szModule", ctypes.c_char * 256), ("szExePath", ctypes.c_char * 260),
    ]

def find_pid(exe_name):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    if snap == -1: raise ctypes.WinError(ctypes.get_last_error())
    pe = PROCESSENTRY32(); pe.dwSize = ctypes.sizeof(pe)
    ok = k32.Process32First(snap, ctypes.byref(pe))
    while ok:
        if pe.szExeFile.decode("latin1").lower() == exe_name.lower():
            k32.CloseHandle(snap); return pe.th32ProcessID
        ok = k32.Process32Next(snap, ctypes.byref(pe))
    k32.CloseHandle(snap); return None

def find_module(pid, mod_name):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid)
    if snap == -1: raise ctypes.WinError(ctypes.get_last_error())
    me = MODULEENTRY32(); me.dwSize = ctypes.sizeof(me)
    ok = k32.Module32First(snap, ctypes.byref(me))
    while ok:
        if me.szModule.decode("latin1").lower() == mod_name.lower():
            k32.CloseHandle(snap)
            return int(me.modBaseAddr or 0), int(me.modBaseSize)
        ok = k32.Module32Next(snap, ctypes.byref(me))
    k32.CloseHandle(snap); return None, None

def read_memory(pid, base, size):
    h = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
    if not h: raise ctypes.WinError(ctypes.get_last_error())
    buf = (ctypes.c_ubyte * size)()
    read = ctypes.c_size_t(0)
    ok = k32.ReadProcessMemory(h, ctypes.c_void_p(base), buf, size, ctypes.byref(read))
    k32.CloseHandle(h)
    if not ok:
        # Read page by page to skip guarded/committed gaps.
        h = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
        out = bytearray(size); page = 0x1000
        for off in range(0, size, page):
            chunk = min(page, size - off)
            tmp = (ctypes.c_ubyte * chunk)()
            got = ctypes.c_size_t(0)
            if k32.ReadProcessMemory(h, ctypes.c_void_p(base+off), tmp, chunk, ctypes.byref(got)):
                out[off:off+got.value] = bytes(tmp[:got.value])
        k32.CloseHandle(h)
        return bytes(out)
    return bytes(buf[:read.value])

ASCII_RE = re.compile(rb"[\x20-\x7e]{6,}")
WIDE_RE  = re.compile(rb"(?:[\x20-\x7e]\x00){6,}")
KEYWORDS = re.compile(
    r"photon|exitgames|nameserver|photonengine|appid|region|app-id|"
    r"ws://|wss://|http://|https://|:5058|:4530|:4531|:4533|:9090|:9093|"
    r"websocket|realtime|fusion|master server|game server|"
    r"authentication|token|steam|ticket|auth|puzzle|challenge|"
    r"online-fix|onlinefix|customserver|custom-server|relay|"
    r"user-agent|host:", re.IGNORECASE)

def extract_strings(blob):
    hits = set()
    for m in ASCII_RE.finditer(blob):
        try: hits.add(m.group().decode("latin1"))
        except: pass
    for m in WIDE_RE.finditer(blob):
        try: hits.add(m.group().decode("utf-16-le").rstrip("\x00"))
        except: pass
    return hits

def main():
    pid = find_pid(TARGET_EXE)
    if not pid:
        print(f"[-] {TARGET_EXE} not running. Launch the game first, wait ~15s, then re-run.")
        sys.exit(1)
    print(f"[+] {TARGET_EXE} PID={pid}")

    base, size = find_module(pid, TARGET_MOD)
    if not base:
        print(f"[-] {TARGET_MOD} not loaded in that process yet.")
        sys.exit(1)
    print(f"[+] {TARGET_MOD} base=0x{base:x} size=0x{size:x}")

    print(f"[*] Reading {size} bytes...")
    blob = read_memory(pid, base, size)
    if not blob:
        print("[-] ReadProcessMemory returned nothing. Run as admin?"); sys.exit(1)

    here = os.path.dirname(os.path.abspath(__file__))
    raw_path = os.path.join(here, "custom_unpacked.bin")
    with open(raw_path, "wb") as f: f.write(blob)
    print(f"[+] Wrote {raw_path}  ({len(blob)} bytes)")

    hits = sorted(extract_strings(blob))
    filt = [s for s in hits if KEYWORDS.search(s)]
    all_path = os.path.join(here, "custom_strings.txt")
    key_path = os.path.join(here, "custom_strings_keywords.txt")
    with open(all_path,  "w", encoding="utf-8", errors="replace") as f:
        f.write("\n".join(hits))
    with open(key_path,  "w", encoding="utf-8", errors="replace") as f:
        f.write("\n".join(filt))
    print(f"[+] {len(hits)} unique strings -> {all_path}")
    print(f"[+] {len(filt)} keyword hits   -> {key_path}")

if __name__ == "__main__":
    main()

"""
Walk every committed page of Mimic Party.exe and pull decrypted strings.

Custom.dll uses an in-place unpacker only for stubs; interesting endpoints
often land in fresh VirtualAlloc'd regions instead. Scan the whole process
address space and grep for URLs/GUIDs/host names/AppIds.
"""

import ctypes
import ctypes.wintypes as wt
import os
import re
import sys

TARGET = "Mimic Party.exe"

PROCESS_QUERY_INFORMATION = 0x0400
PROCESS_VM_READ = 0x0010
MEM_COMMIT = 0x1000
PAGE_NOACCESS = 0x01
PAGE_GUARD = 0x100
READABLE_MASK = 0xEE  # READONLY|READWRITE|WRITECOPY|EXECUTE_READ|EXECUTE_READWRITE|EXECUTE_WRITECOPY
MAX_REGION = 128 * 1024 * 1024

TH32CS_SNAPPROCESS = 0x00000002

k32 = ctypes.WinDLL("kernel32", use_last_error=True)

class PROCESSENTRY32(ctypes.Structure):
    _fields_ = [
        ("dwSize", wt.DWORD), ("cntUsage", wt.DWORD),
        ("th32ProcessID", wt.DWORD), ("th32DefaultHeapID", ctypes.c_void_p),
        ("th32ModuleID", wt.DWORD), ("cntThreads", wt.DWORD),
        ("th32ParentProcessID", wt.DWORD), ("pcPriClassBase", wt.LONG),
        ("dwFlags", wt.DWORD), ("szExeFile", ctypes.c_char * 260),
    ]

class MEMORY_BASIC_INFORMATION64(ctypes.Structure):
    _fields_ = [
        ("BaseAddress", ctypes.c_ulonglong),
        ("AllocationBase", ctypes.c_ulonglong),
        ("AllocationProtect", wt.DWORD),
        ("__alignment1", wt.DWORD),
        ("RegionSize", ctypes.c_ulonglong),
        ("State", wt.DWORD),
        ("Protect", wt.DWORD),
        ("Type", wt.DWORD),
        ("__alignment2", wt.DWORD),
    ]

def find_pid(name):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    pe = PROCESSENTRY32(); pe.dwSize = ctypes.sizeof(pe)
    ok = k32.Process32First(snap, ctypes.byref(pe))
    while ok:
        if pe.szExeFile.decode("latin1").lower() == name.lower():
            k32.CloseHandle(snap); return pe.th32ProcessID
        ok = k32.Process32Next(snap, ctypes.byref(pe))
    k32.CloseHandle(snap); return None

def walk_regions(pid):
    h = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
    if not h: raise ctypes.WinError(ctypes.get_last_error())
    addr = 0
    mbi = MEMORY_BASIC_INFORMATION64()
    sz  = ctypes.sizeof(mbi)
    while True:
        r = k32.VirtualQueryEx(h, ctypes.c_void_p(addr), ctypes.byref(mbi), sz)
        if not r: break
        yield h, mbi.BaseAddress, mbi.RegionSize, mbi.State, mbi.Protect
        addr = mbi.BaseAddress + mbi.RegionSize
        if addr > 0x00007FFFFFFF0000: break
    k32.CloseHandle(h)

CHUNK = 4 * 1024 * 1024
_CHUNK_BUF = (ctypes.c_ubyte * CHUNK)()

def read(h, base, size):
    out = bytearray()
    off = 0
    while off < size:
        n = min(CHUNK, size - off)
        got = ctypes.c_size_t(0)
        if k32.ReadProcessMemory(h, ctypes.c_void_p(base + off), _CHUNK_BUF, n, ctypes.byref(got)):
            if got.value:
                out += bytes(_CHUNK_BUF[:got.value])
        off += n
    return bytes(out)

ASCII = re.compile(rb"[\x20-\x7e]{6,}")
WIDE  = re.compile(rb"(?:[\x20-\x7e]\x00){6,}")

URL_PAT = re.compile(r"(?:https?|wss?)://[A-Za-z0-9./:_%?&=+#-]{6,}", re.I)
DOMAIN  = re.compile(r"\b[a-z0-9-]{2,}\.[a-z0-9-]{2,}\.[a-z]{2,10}\b", re.I)
IP_PAT  = re.compile(r"\b(?:\d{1,3}\.){3}\d{1,3}(?::\d{1,5})?\b")
GUID    = re.compile(r"[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}", re.I)
KEYS    = re.compile(r"photon|exit|realtime|fusion|nameserver|appid|region|"
                     r"master|game.?server|websocket|ticket|token|auth|"
                     r"online-?fix|relay|host:|user-agent|:5058|:4533|:5055|:4530|:5056|:4531", re.I)

def strings_of(blob):
    out = set()
    for m in ASCII.finditer(blob):
        try: out.add(m.group().decode("latin1"))
        except: pass
    for m in WIDE.finditer(blob):
        try: out.add(m.group().decode("utf-16-le").rstrip("\x00"))
        except: pass
    return out

def main():
    pid = find_pid(TARGET)
    if not pid:
        print(f"[-] {TARGET} not running"); sys.exit(1)
    print(f"[+] {TARGET} PID={pid}")

    here = os.path.dirname(os.path.abspath(__file__))
    urls, domains, ips, guids, keys = set(), set(), set(), set(), set()
    regions_read = 0
    bytes_read = 0

    def dump(name, s):
        p = os.path.join(here, name)
        with open(p, "w", encoding="utf-8", errors="replace") as f:
            f.write("\n".join(sorted(s)))

    def flush():
        dump("proc_urls.txt", urls)
        dump("proc_domains.txt", domains)
        dump("proc_ips.txt", ips)
        dump("proc_guids.txt", guids)
        dump("proc_keys.txt", keys)

    try:
        for h, base, size, state, prot in walk_regions(pid):
            if state != MEM_COMMIT: continue
            if prot & (PAGE_NOACCESS | PAGE_GUARD): continue
            if not (prot & READABLE_MASK): continue
            if size > MAX_REGION:
                continue
            blob = read(h, base, size)
            if not blob: continue
            regions_read += 1
            bytes_read += len(blob)

            for s in strings_of(blob):
                for m in URL_PAT.finditer(s):    urls.add(m.group())
                for m in DOMAIN.finditer(s):     domains.add(m.group())
                for m in IP_PAT.finditer(s):     ips.add(m.group())
                for m in GUID.finditer(s):       guids.add(m.group().lower())
                if KEYS.search(s):               keys.add(s)

            if regions_read % 50 == 0:
                print(f"    ... {regions_read} regions, {bytes_read/1e6:.0f} MB "
                      f"| urls={len(urls)} dom={len(domains)} guid={len(guids)} keys={len(keys)}",
                      flush=True)
                flush()
    except KeyboardInterrupt:
        print("[!] interrupted, flushing partial results")

    print(f"[+] Scanned {regions_read} regions, {bytes_read/1e6:.1f} MB")
    flush()
    print(f"    urls={len(urls)} domains={len(domains)} ips={len(ips)} guids={len(guids)} keys={len(keys)}")

if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""
Steam Pattern Generator & Synchronizer for OpenSteamTool.
Extracts and generates {sha256}.toml pattern files directly from steamclient64.dll and steamui.dll.
"""

import os
import sys
import hashlib
import re
import struct
from pathlib import Path

# FNV-1a 32-bit hash
def fnv1a_32(text: str) -> int:
    h = 0x811C9DC5
    for b in text.encode('ascii'):
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h

# Verified master signatures
STEAMCLIENT_SIGNATURES = [
    {
        "name": "BBuildAndAsyncSendFrame",
        "sig": "48 8B C4 55 48 8D 68 A1 48 81 EC C0 00 00 00 48 89 70 18"
    },
    {
        "name": "BuildDepotDependency",
        "sig": "48 8B C4 4C 89 48 20 89 50 10 48 89 48 08 55 48 8D A8 ?? ?? FF FF 48 81 EC"
    },
    {
        "name": "BuildSpawnEnvBlock",
        "sig": "4C 89 4C 24 20 4C 89 44 24 18 48 89 54 24 10 48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? FF FF"
    },
    {
        "name": "CUtlBufferEnsureCapacity",
        "sig": "48 89 5C 24 08 57 48 83 EC 30 48 8B D9 8D 7A 01"
    },
    {
        "name": "CUtlMemoryGrow",
        "sig": "48 89 5C 24 10 57 48 83 EC 30 8B FA 48 8B D9 8B 51 08 8B 49 10 8D 04 39"
    },
    {
        "name": "CheckAppOwnership",
        "sig": "48 8B C4 89 50 10 48 89 48 08 55 53"
    },
    {
        "name": "CloseAppCloud",
        "sig": "48 89 5C 24 10 57 48 83 EC 30 8B FA 48 8B D9 85 D2"
    },
    {
        "name": "ConfigStoreGetBinary",
        "sig": "40 53 55 56 57 48 83 EC 38 48 63 FA 49 8B E9"
    },
    {
        "name": "GetAppDataFromAppInfo",
        "sig": "40 53 55 56 57 41 56 41 57 48 81 EC 78 01 00 00"
    },
    {
        "name": "GetAppIDForCurrentPipe",
        "sig": "8B 81 ?? ?? 00 00 83 F8 FF 74"
    },
    {
        "name": "GetOrAddAppData",
        "sig": "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 8B FA 48 8B F1 48 85 D2"
    },
    {
        "name": "GetPackageInfo",
        "sig": "48 89 5C 24 18 89 54 24 10 55 56 57 48 83 EC 20 44 8B 49 20"
    },
    {
        "name": "GetPipeClient",
        "sig": "85 D2 74 ?? 44 0F B7 CA 44 3B 49"
    },
    {
        "name": "IPCProcessMessage",
        "sig": "48 89 5C 24 18 48 89 6C 24 20 57 41 54 41 55 41 56 41 57 48 83 EC 30"
    },
    {
        "name": "KeyValues_FindOrCreateKey",
        "sig": "48 8B C4 57 48 81 EC 50 04 00 00"
    },
    {
        "name": "KeyValues_ReadAsBinary",
        "sig": "40 55 53 56 57 41 56 48 8D AC 24 ?? ?? FF FF 48 81 EC"
    },
    {
        "name": "LoadDepotDecryptionKey",
        "sig": "40 53 55 56 57 48 83 EC 38 48 63 FA 49 8B E9"
    },
    {
        "name": "LoadPackage",
        "sig": "48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8B F2 8B F9 48 8B D9 85 D2"
    },
    {
        "name": "MarkLicenseAsChanged",
        "sig": "48 89 5C 24 08 57 48 83 EC 20 8B FA 48 8B D9 85 D2 74 ?? 48 8B 89"
    },
    {
        "name": "OptedInMask",
        "sig": "40 53 48 83 EC 20 48 8B 01 48 8B D9 FF 90 28 01 00 00"
    },
    {
        "name": "PchMsgNameFromEMsg",
        "sig": "83 F9 04 74 ?? 83 F9 09 74 ?? 83 F9 0E 74"
    },
    {
        "name": "ProcessPendingLicenseUpdates",
        "sig": "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 84 C0 74 ?? 48 8B 0B"
    },
    {
        "name": "RecvPkt",
        "sig": "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 40 49 8B F8 8B F2 48 8B D9"
    },
    {
        "name": "SendCallbackToPipe",
        "sig": "48 8B C4 48 89 58 10 48 89 68 18 48 89 70 20 57 41 56 41 57 48 83 EC 30"
    },
    {
        "name": "SpawnProcess",
        "sig": "48 8B C4 55 41 54 41 55 41 56 41 57 48 8D A8 ?? ?? FF FF 48 81 EC"
    },
    {
        "name": "YldLoadDepotManifest",
        "sig": "48 8B C4 4C 89 48 20 4C 89 40 18 89 50 10 48 89 48 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? FF FF"
    }
]

STEAMUI_SIGNATURES = [
    {
        "name": "AddProtobufAsBinary",
        "sig": "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 41 56 41 57 48 8B EC 48 83 EC 40"
    },
    {
        "name": "BuildCompleteAppOverviewChange",
        "sig": "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 41 56 41 57 48 83 EC 40 48 8B F2"
    },
    {
        "name": "CSteamUIAppControllerRunFrame",
        "sig": "40 53 48 83 EC 20 80 B9 48 01 00 00 00 48 8B D9 74"
    },
    {
        "name": "FillInAppOverview",
        "sig": "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 30 48 8B F9 48 8B EA"
    },
    {
        "name": "GetAppByID",
        "sig": "40 53 48 83 EC 20 8B D2 48 8B D9 E8 ?? ?? ?? ?? 48 85 C0 74 ?? 48 8B C8 48 83 C4 20 5B E9"
    },
    {
        "name": "GetTopManager",
        "sig": "48 83 EC 28 48 8B 0D ?? ?? ?? ?? 48 85 C9 75 ?? E8 ?? ?? ?? ?? 48 8B C8 48 83 C4 28"
    },
    {
        "name": "LoadModuleWithPath",
        "sig": "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 30 48 8B F9 48 8B F2 48 8B CA"
    },
    {
        "name": "MarkAppChange",
        "sig": "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 20 8B F2 48 8B F9 8B D2 48 8B CF"
    },
    {
        "name": "RepeatedFieldUint32_Add",
        "sig": "48 89 5C 24 08 57 48 83 EC 20 48 8B D9 8B 49 04 3B 49 08"
    },
    {
        "name": "ShouldShowAppInLibrary",
        "sig": "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B D9 8B 51 08 85 D2"
    }
]

class PEFile:
    def __init__(self, data: bytes):
        self.data = data
        self.sections = []
        self._parse()

    def _parse(self):
        if self.data[:2] != b'MZ':
            raise ValueError("Invalid DOS header")
        e_lfanew = struct.unpack_from('<I', self.data, 0x3C)[0]
        if self.data[e_lfanew:e_lfanew+4] != b'PE\x00\x00':
            raise ValueError("Invalid PE signature")
        
        num_sections = struct.unpack_from('<H', self.data, e_lfanew + 6)[0]
        opt_hdr_size = struct.unpack_from('<H', self.data, e_lfanew + 20)[0]
        sec_hdr_start = e_lfanew + 24 + opt_hdr_size

        for i in range(num_sections):
            sh = sec_hdr_start + i * 40
            sec_name = self.data[sh:sh+8].rstrip(b'\x00').decode('latin-1', 'replace')
            v_size, v_addr, r_size, r_ptr = struct.unpack_from('<IIII', self.data, sh + 8)
            self.sections.append({
                'name': sec_name,
                'va': v_addr,
                'vsize': v_size,
                'raw_ptr': r_ptr,
                'raw_size': r_size
            })

    def offset_to_rva(self, file_offset: int) -> int:
        for s in self.sections:
            if s['raw_ptr'] <= file_offset < s['raw_ptr'] + s['raw_size']:
                return s['va'] + (file_offset - s['raw_ptr'])
        return file_offset

def sig_to_regex(sig_str: str) -> bytes:
    parts = sig_str.strip().split()
    regex_parts = []
    for p in parts:
        if p == '??' or p == '?':
            regex_parts.append(rb'.')
        else:
            regex_parts.append(re.escape(bytes.fromhex(p)))
    return b''.join(regex_parts)

def generate_toml(dll_path: Path, signatures: list, output_path: Path) -> dict:
    with open(dll_path, 'rb') as f:
        data = f.read()

    sha256 = hashlib.sha256(data).hexdigest().lower()
    pe = PEFile(data)

    results = {}
    lines = []

    for item in signatures:
        name = item['name']
        sig = item['sig']
        h = fnv1a_32(name)
        hex_key = f"0x{h:08X}"
        regex = sig_to_regex(sig)

        matches = [m.start() for m in re.finditer(regex, data, re.DOTALL)]
        if not matches:
            # signature failed to find direct match
            continue

        file_offset = matches[0]
        rva = pe.offset_to_rva(file_offset)
        rva_hex = f"0x{rva:X}"

        results[hex_key] = {
            "name": name,
            "rva": rva_hex,
            "sig": sig
        }

        lines.append(f"[{hex_key}]")
        lines.append(f'name = "{name}"')
        lines.append(f'rva = "{rva_hex}"')
        lines.append(f'sig = "{sig}"')
        lines.append("")

    if output_path:
        output_path.parent.mkdir(parents=True, exist_ok=True)
        with open(output_path, 'w', encoding='utf-8') as f:
            f.write("\n".join(lines).strip() + "\n")

    return {
        "sha256": sha256,
        "matched": len(results),
        "total": len(signatures),
        "path": output_path
    }

def main():
    steam_dir = Path(r"C:\Program Files (x86)\Steam")
    steamclient_dll = steam_dir / "steamclient64.dll"
    steamui_dll = steam_dir / "steamui.dll"

    print(f"Scanning Steam binaries in {steam_dir}...")
    if steamclient_dll.exists():
        out_client = steam_dir / "opensteamtool" / "pattern" / "steamclient"
        res_sc = generate_toml(steamclient_dll, STEAMCLIENT_SIGNATURES, None)
        target_file = out_client / f"{res_sc['sha256']}.toml"
        generate_toml(steamclient_dll, STEAMCLIENT_SIGNATURES, target_file)
        print(f"steamclient64.dll: {res_sc['matched']}/{res_sc['total']} matched -> {target_file}")

    if steamui_dll.exists():
        out_ui = steam_dir / "opensteamtool" / "pattern" / "steamui"
        res_ui = generate_toml(steamui_dll, STEAMUI_SIGNATURES, None)
        target_file = out_ui / f"{res_ui['sha256']}.toml"
        generate_toml(steamui_dll, STEAMUI_SIGNATURES, target_file)
        print(f"steamui.dll: {res_ui['matched']}/{res_ui['total']} matched -> {target_file}")

if __name__ == "__main__":
    main()

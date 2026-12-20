import pefile
import re

with open(r"C:\Program Files (x86)\Steam\steamclient64.dll", "rb") as f:
    dll_data = f.read()

pe = pefile.PE(data=dll_data)
text_section = None
for s in pe.sections:
    name = s.Name.decode(errors='ignore').strip('\x00')
    if name == '.text':
        text_section = s
        break

text_bytes = dll_data[text_section.PointerToRawData : text_section.PointerToRawData + text_section.SizeOfRawData]
text_va = text_section.VirtualAddress

client_sigs = {
    "BBuildAndAsyncSendFrame": "48 8B C4 55 48 8D 68 A1 48 81 EC C0 00 00 00 48 89 70 18",
    "BuildDepotDependency": "48 8B C4 4C 89 48 20 89 50 10 48 89 48 08 55 48 8D A8",
    "BuildSpawnEnvBlock": "4C 89 4C 24 20 4C 89 44 24 18 48 89 54 24 10 48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24",
    "CUtlBufferEnsureCapacity": "48 89 5C 24 08 57 48 83 EC 30 48 8B D9 8D 7A 01",
    "CUtlMemoryGrow": "48 89 5C 24 10 57 48 83 EC 30 8B FA 48 8B D9 8B 51 08 8B 49 10 8D 04 39",
    "CheckAppOwnership": "48 8B C4 89 50 10 48 89 48 08 55 53",
    "CloseAppCloud": "48 89 5C 24 10 57 48 83 EC 30 8B FA 48 8B D9 85 D2",
    "ConfigStoreGetBinary": "40 53 55 56 57 48 83 EC 38 48 63 FA 49 8B E9",
    "GetAppDataFromAppInfo": "40 53 55 56 57 41 56 41 57 48 81 EC 78 01 00 00",
    "GetPackageInfo": "48 89 5C 24 18 89 54 24 10 55 56 57 48 83 EC 20 44 8B 49 20",
    "GetPipeClient": "85 D2 74 ?? 44 0F B7 CA 44 3B 49",
    "IPCProcessMessage": "48 89 5C 24 18 48 89 6C 24 20 57 41 54 41 55 41 56 41 57 48 83 EC 30",
    "KeyValues_ReadAsBinary": "40 55 53 56 57 41 56 48 8D AC 24 ?? ?? FF FF 48 81 EC",
    "LoadDepotDecryptionKey": "40 53 55 56 57 48 83 EC 38 48 63 FA 49 8B E9",
    "RecvPkt": "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 40 49 8B F8 8B ?? 48 8B",
    "OptedInMask": "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 30 48 8B DA 48 8B F9 48 8B 0D ?? ?? ?? ??"
}

def sig_to_pattern(sig):
    parts = sig.split()
    regex_parts = []
    for p in parts:
        if p == '??' or p == '?':
            regex_parts.append(b'.')
        else:
            regex_parts.append(re.escape(bytes.fromhex(p)))
    return re.compile(b''.join(regex_parts), re.DOTALL)

for name, sig in client_sigs.items():
    regex = sig_to_pattern(sig)
    matches = list(regex.finditer(text_bytes))
    if matches:
        rvas = [hex(text_va + m.start()) for m in matches]
        print(f"[FOUND] {name}: {', '.join(rvas)}")
    else:
        print(f"[NOT FOUND] {name}")

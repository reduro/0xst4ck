import pefile
import re

with open(r"C:\Program Files (x86)\Steam\steamui.dll", "rb") as f:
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

sigs = {
    "FillInAppOverview": "48 89 54 24 10 48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E1 48 81 EC B8 00 00 00",
    "BuildCompleteAppOverviewChange": "4C 89 44 24 18 48 89 54 24 10 48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E1",
    "CSteamUIAppControllerRunFrame": "48 89 5C 24 10 48 89 6C 24 18 56 57 41 54 41 56 41 57 48 83 EC 40 0F 29 74 24 30",
    "AddProtobufAsBinary": "40 53 55 56 57 48 83 EC 28 48 8B 05 ?? ?? ?? ?? 48 8B F2",
    "GetAppByID": "89 54 24 10 53 48 83 EC 40 48 8B 05 ?? ?? ?? ??",
    "GetTopManager": "48 8B 05 C9 2C B1 00 C3",
    "LoadModuleWithPath": "48 89 5C 24 18 55 56 41 57 48 83 EC 40",
    "MarkAppChange": "48 83 EC 78 48 8B 05 ?? ?? ?? ?? 48 89 74 24 70",
    "RepeatedFieldUint32_Add": "48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 8B 31 48 8B F9 8B 49 04",
    "ShouldShowAppInLibrary": "40 53 48 83 EC 20 48 8B 01 48 8B D9 FF 10 3D D6 0C 09 00"
}

def sig_to_pattern(sig):
    parts = sig.split()
    pattern = bytearray()
    mask = []
    regex_parts = []
    for p in parts:
        if p == '??' or p == '?':
            regex_parts.append(b'.')
        else:
            regex_parts.append(re.escape(bytes.fromhex(p)))
    return re.compile(b''.join(regex_parts), re.DOTALL)

for name, sig in sigs.items():
    regex = sig_to_pattern(sig)
    matches = list(regex.finditer(text_bytes))
    if matches:
        rvas = [hex(text_va + m.start()) for m in matches]
        print(f"[FOUND] {name}: {', '.join(rvas)}")
    else:
        print(f"[NOT FOUND] {name}")

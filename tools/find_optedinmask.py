import pefile
import re

with open(r"C:\Program Files (x86)\Steam\steamclient64.dll", "rb") as f:
    dll_data = f.read()

pe = pefile.PE(data=dll_data)
for s in pe.sections:
    name = s.Name.decode(errors='ignore').strip('\x00')
    if name == '.text':
        text_section = s
        break

text_bytes = dll_data[text_section.PointerToRawData : text_section.PointerToRawData + text_section.SizeOfRawData]
text_va = text_section.VirtualAddress

# Where is OptedInMask called or defined?
# Old sig: 48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 30 48 8B DA 48 8B F9 48 8B 0D ?? ?? ?? ??
# Let's search with relaxed pattern: 48 89 5C 24 ?? 48 89 6C 24 ?? 48 89 74 24 ?? 57 48 83 EC
pattern = re.compile(b'\x48\x89\x5C\x24.\x48\x89\x6C\x24.\x48\x89\x74\x24.\x57\x48\x83\xEC', re.DOTALL)
matches = list(pattern.finditer(text_bytes))
print(f"Candidates for prologue: {len(matches)}")

# Let's search strings for OptedInMask or SteamChina or similar in .rdata
for s in pe.sections:
    name = s.Name.decode(errors='ignore').strip('\x00')
    if name == '.rdata':
        rdata_bytes = dll_data[s.PointerToRawData : s.PointerToRawData + s.SizeOfRawData]
        rdata_va = s.VirtualAddress
        for m in re.finditer(b'OptedInMask', rdata_bytes):
            print(f"Found 'OptedInMask' string at rdata RVA {hex(rdata_va + m.start())}")

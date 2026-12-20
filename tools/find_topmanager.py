import pefile
import re

with open(r"C:\Program Files (x86)\Steam\steamui.dll", "rb") as f:
    dll_data = f.read()

pe = pefile.PE(data=dll_data)
for s in pe.sections:
    name = s.Name.decode(errors='ignore').strip('\x00')
    if name == '.text':
        text_section = s
        break

text_bytes = dll_data[text_section.PointerToRawData : text_section.PointerToRawData + text_section.SizeOfRawData]
text_va = text_section.VirtualAddress

# Where is GetTopManager called?
# Let's find callers of GetTopManager or functions returning a singleton
# In SteamUI, GetTopManager: mov rax, cs:g_pSteamUIAppController; ret
# Pattern: 48 8B 05 ?? ?? ?? ?? C3
matches = list(re.finditer(b'\x48\x8B\x05....\xC3', text_bytes))
print(f"Candidates for 48 8B 05 ?? ?? ?? ?? C3: {len(matches)}")

# Let's check callers in CSteamUIAppControllerRunFrame (0x64ba80) or FillInAppOverview (0x63b0c0)
# Let's disassemble CSteamUIAppControllerRunFrame to see what it references
import capstone
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

rva = 0x64ba80
offset = text_section.PointerToRawData + (rva - text_va)
code = dll_data[offset:offset+128]
print(f"--- CSteamUIAppControllerRunFrame 0x64ba80 ---")
for i in md.disasm(code, rva):
    print(f"  {hex(i.address)}: {i.mnemonic} {i.op_str}")

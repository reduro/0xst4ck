import pefile

pe = pefile.PE(r"C:\Program Files (x86)\Steam\OpenSteamTool.dll")

# Find section for RVA 0x7791a
rva = 0x7791a
for section in pe.sections:
    s_va = section.VirtualAddress
    s_size = section.Misc_VirtualSize
    name = section.Name.decode(errors='ignore').strip('\x00')
    if s_va <= rva < s_va + s_size:
        print(f"RVA {hex(rva)} in section {name} (VA {hex(s_va)} - {hex(s_va+s_size)})")
        offset = section.PointerToRawData + (rva - s_va)
        print(f"File offset: {hex(offset)}")
        
# Check exports
if hasattr(pe, 'DIRECTORY_ENTRY_EXPORT'):
    for exp in pe.DIRECTORY_ENTRY_EXPORT.symbols:
        print(f"Export: {exp.name} at RVA {hex(exp.address)}")

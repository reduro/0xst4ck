import pefile

pe = pefile.PE(r"C:\Program Files (x86)\Steam\OpenSteamTool.dll")

# Read bytes around 0x7791a
rva = 0x7791a
for section in pe.sections:
    s_va = section.VirtualAddress
    s_size = section.Misc_VirtualSize
    if s_va <= rva < s_va + s_size:
        offset = section.PointerToRawData + (rva - s_va)
        break

with open(r"C:\Program Files (x86)\Steam\OpenSteamTool.dll", "rb") as f:
    f.seek(offset - 64)
    code = f.read(128)

try:
    import capstone
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    for i in md.disasm(code, rva - 64):
        mark = ">>> " if i.address == rva else "    "
        print(f"{mark}{hex(i.address)}: {i.mnemonic} {i.op_str}")
except ImportError:
    print(code.hex())

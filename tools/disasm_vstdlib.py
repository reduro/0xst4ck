import pefile
import capstone

pe = pefile.PE(r"C:\Program Files (x86)\Steam\vstdlib_s64.dll")

rva = 0x2c990
offset = None
for section in pe.sections:
    s_va = section.VirtualAddress
    s_size = section.Misc_VirtualSize
    if s_va <= rva < s_va + s_size:
        offset = section.PointerToRawData + (rva - s_va)
        break

with open(r"C:\Program Files (x86)\Steam\vstdlib_s64.dll", "rb") as f:
    f.seek(offset - 32)
    code = f.read(64)

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for i in md.disasm(code, rva - 32):
    mark = ">>> " if i.address == rva else "    "
    print(f"{mark}{hex(i.address)}: {i.mnemonic} {i.op_str}")

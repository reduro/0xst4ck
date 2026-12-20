import pefile
import capstone

pe = pefile.PE(r"C:\Program Files (x86)\Steam\steamclient64.dll")

rva_start = 0xaa8d10
length = 1000
for section in pe.sections:
    s_va = section.VirtualAddress
    s_size = section.Misc_VirtualSize
    if s_va <= rva_start < s_va + s_size:
        offset = section.PointerToRawData + (rva_start - s_va)
        break

with open(r"C:\Program Files (x86)\Steam\steamclient64.dll", "rb") as f:
    f.seek(offset)
    code = f.read(length)

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for i in md.disasm(code, rva_start):
    if i.mnemonic == 'call':
        print(f"  {hex(i.address)}: {i.mnemonic} {i.op_str}")

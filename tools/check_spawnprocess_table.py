import pefile
import capstone

pe = pefile.PE(r"C:\Program Files (x86)\Steam\steamclient64.dll")

def disasm_range(rva, count=30):
    for section in pe.sections:
        s_va = section.VirtualAddress
        s_size = section.Misc_VirtualSize
        if s_va <= rva < s_va + s_size:
            offset = section.PointerToRawData + (rva - s_va)
            break
    with open(r"C:\Program Files (x86)\Steam\steamclient64.dll", "rb") as f:
        f.seek(offset)
        code = f.read(count * 8)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    print(f"--- RVA {hex(rva)} ---")
    for i in md.disasm(code, rva):
        print(f"  {hex(i.address)}: {i.mnemonic} {i.op_str}")

disasm_range(0xa1e550, 40)

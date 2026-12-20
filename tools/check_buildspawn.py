import pefile
import capstone

pe = pefile.PE(r"C:\Program Files (x86)\Steam\steamclient64.dll")

def disasm_func(rva, length=256):
    for section in pe.sections:
        s_va = section.VirtualAddress
        s_size = section.Misc_VirtualSize
        if s_va <= rva < s_va + s_size:
            offset = section.PointerToRawData + (rva - s_va)
            break
    with open(r"C:\Program Files (x86)\Steam\steamclient64.dll", "rb") as f:
        f.seek(offset)
        code = f.read(length)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    print(f"--- RVA {hex(rva)} ---")
    for i in md.disasm(code, rva):
        print(f"  {hex(i.address)}: {i.mnemonic} {i.op_str}")

disasm_func(0xaa8be0, 300)

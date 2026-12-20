import pefile
import capstone

pe = pefile.PE(r"C:\Program Files (x86)\Steam\steamui.dll")

def disasm_func(rva, name):
    for section in pe.sections:
        s_va = section.VirtualAddress
        s_size = section.Misc_VirtualSize
        if s_va <= rva < s_va + s_size:
            offset = section.PointerToRawData + (rva - s_va)
            break
    with open(r"C:\Program Files (x86)\Steam\steamui.dll", "rb") as f:
        f.seek(offset)
        code = f.read(48)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    print(f"--- {name} at {hex(rva)} ---")
    for i in md.disasm(code, rva):
        print(f"  {hex(i.address)}: {i.mnemonic} {i.op_str}")

disasm_func(0x72cb40, "RepeatedFieldUint32_Add 1")
disasm_func(0x72cc70, "RepeatedFieldUint32_Add 2")

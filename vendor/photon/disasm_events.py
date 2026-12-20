import pefile, capstone

ga_path = r"C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll"
pe = pefile.PE(ga_path, fast_load=True)

with open(ga_path, "rb") as f:
    ga_data = f.read()

def rva_to_offset(rva):
    for s in pe.sections:
        if s.VirtualAddress <= rva < s.VirtualAddress + s.Misc_VirtualSize:
            return s.PointerToRawData + (rva - s.VirtualAddress)
    return None

off = rva_to_offset(0x8F31F4)
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
code = ga_data[off:off+128]
print("Event 102 handler (0x8F31F4):")
for ins in md.disasm(code, 0x8F31F4):
    print(f"  0x{ins.address:X}: {ins.mnemonic} {ins.op_str}")
    if ins.mnemonic == 'ret': break

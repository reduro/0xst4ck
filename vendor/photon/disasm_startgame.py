import pefile, capstone

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

with open(ga_path, 'rb') as f:
    dll = f.read()

rva = 0x875C80
off = pe.get_offset_from_rva(rva)
code = dll[off:off+0x100]

print("=== Disassembly of NetworkRunner.StartGame (0x875C80) ===")
for i in cs.disasm(code, rva):
    print(f'  0x{i.address:x}: {i.mnemonic} {i.op_str}')
    if i.address >= rva + 0x60:
        break

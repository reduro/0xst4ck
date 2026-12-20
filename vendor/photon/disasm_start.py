import pefile, capstone

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

with open(ga_path, 'rb') as f:
    dll = f.read()

off = pe.get_offset_from_rva(0xa33e30)
code = dll[off:off+0x80]
print("=== Disassembly of 0xa33e30 ===")
for i in cs.disasm(code, 0xa33e30):
    print(f'  0x{i.address:x}: {i.mnemonic} {i.op_str}')

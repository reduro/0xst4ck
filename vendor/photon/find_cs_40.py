import pefile, capstone

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

with open(ga_path, 'rb') as f:
    dll = f.read()

# CloudServices methods are around 0x801000..0x80a000
off = pe.get_offset_from_rva(0x801000)
code = dll[off:off+0x9000]

print("Searching stores to [+0x40] in CloudServices range (0x801000..0x80A000)...")
for i in cs.disasm(code, 0x801000):
    if 'mov' in i.mnemonic and '[rcx + 0x40]' in i.op_str or '[rsi + 0x40]' in i.op_str or '[rdi + 0x40]' in i.op_str or '[rbx + 0x40]' in i.op_str:
        print(f'  0x{i.address:x}: {i.mnemonic} {i.op_str}')

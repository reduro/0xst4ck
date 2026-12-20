import pefile, capstone

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

with open(ga_path, 'rb') as f:
    dll = f.read()

rva = 0x875C80
off = pe.get_offset_from_rva(rva)
code = dll[off:off+0x1100]

for i in cs.disasm(code, rva):
    if 'd134c0' in i.op_str:
        print(f'Call to Task.FromResult at 0x{i.address:x}')

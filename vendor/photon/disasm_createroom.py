import pefile, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)

with open(ga_path, 'rb') as f:
    dll = f.read()

# Let's search for StartGameArgs in Mimick.FusionNet methods
# In StartRunner (RVA 0x1F41400) and TryStartRunner (RVA 0x1F421B0) and CreateRoom (RVA 0x1F34A20)
# Let's inspect CreateRoom (RVA 0x1F34A20)
off = pe.get_offset_from_rva(0x1F34A20)
code = dll[off:off+0x300]

import capstone
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
print("=== Disassembly of CreateRoom (0x1F34A20) ===")
for i in cs.disasm(code, 0x1F34A20):
    print(f'  0x{i.address:x}: {i.mnemonic} {i.op_str}')
    if i.address >= 0x1F34B20:
        break

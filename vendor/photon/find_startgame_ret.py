import pefile, capstone

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

with open(ga_path, 'rb') as f:
    dll = f.read()

rva = 0x875C80
off = pe.get_offset_from_rva(rva)
code = dll[off:off+0x3000]

instructions = list(cs.disasm(code, rva))
rets = [idx for idx, i in enumerate(instructions) if i.mnemonic == 'ret']
print(f'Found {len(rets)} rets:')
for r_idx in rets:
    inst = instructions[r_idx]
    print(f'=== ret at 0x{inst.address:x} ===')
    for j in range(max(0, r_idx - 8), r_idx + 1):
        i = instructions[j]
        print(f'  0x{i.address:x}: {i.mnemonic} {i.op_str}')

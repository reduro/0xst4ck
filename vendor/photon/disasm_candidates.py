import pefile, capstone

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

with open(ga_path, 'rb') as f:
    dll = f.read()

candidate_rvas = [
    0x1F4C0B0, 0x1F4CBB0, 0x1F4D090, 0x1F4DB60, 0x1F4D9D0,
    0x1F4E040, 0x1F4D770, 0x1F4C260, 0x1F4C460, 0x1F4D890,
    0x1F4E310, 0x1F4CE10, 0x1F4C4F0, 0x1F4C9F0, 0x1F4C7C0,
    0x1F4C8C0, 0x1F4DE50, 0x1F4D4C0
]

for rva in candidate_rvas:
    off = pe.get_offset_from_rva(rva)
    code = dll[off:off+0x60]
    print(f'=== Method at RVA 0x{rva:X} ===')
    for i in cs.disasm(code, rva):
        print(f'  0x{i.address:x}: {i.mnemonic} {i.op_str}')
        if i.mnemonic == 'call':
            break

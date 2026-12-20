import pefile, capstone, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

with open(ga_path, 'rb') as f:
    dll = f.read()

start_rva = 0x1F498D0
end_rva = 0x1F4B330

off = pe.get_offset_from_rva(start_rva)
code = dll[off:off + (end_rva - start_rva)]

# Disassemble and find all string loads (lea r.. [rip + ...]) or calls
instructions = list(cs.disasm(code, start_rva))

# Let's inspect all places where a string or call is made before a Debug.LogWarning
# Look at calls in the function
for idx, i in enumerate(instructions):
    # Find calls
    if i.mnemonic == 'call':
        target = i.op_str
        # print context around calls that look like logging
        # If call is to something interesting
        pass

# Let's search for float comparisons in instructions:
for idx, i in enumerate(instructions):
    if i.mnemonic in ['comiss', 'ucomiss', 'cmp']:
        # print instruction
        if 'xmm' in i.op_str or 'dword' in i.op_str:
            print(f'0x{i.address:x}: {i.mnemonic} {i.op_str}')
            for j in range(max(0, idx - 3), min(len(instructions), idx + 6)):
                inst = instructions[j]
                print(f'   0x{inst.address:x}: {inst.mnemonic} {inst.op_str}')
            print('-------------------------------------------')

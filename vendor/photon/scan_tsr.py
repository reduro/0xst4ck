import pefile, capstone, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

with open(ga_path, 'rb') as f:
    dll = f.read()

start_rva = 0x1F498D0
end_rva = 0x1F4B330
off = pe.get_offset_from_rva(start_rva)
sz = end_rva - start_rva
code = dll[off:off+sz]

print(f"Scanning <TryStartRunner>d__143:MoveNext (size {sz} bytes)...")

# Disassemble and look for calls to Debug.LogWarning or references to 30.0f
instructions = list(cs.disasm(code, start_rva))

for idx, i in enumerate(instructions):
    # Check for comiss or ucomiss or cmp with float or int
    if '30' in i.op_str or 'abandon' in i.op_str or '1e' in i.op_str:
        # print context
        print(f"Match at 0x{i.address:x}: {i.mnemonic} {i.op_str}")
        for j in range(max(0, idx - 5), min(len(instructions), idx + 10)):
            inst = instructions[j]
            prefix = "--> " if j == idx else "    "
            print(f"{prefix}0x{inst.address:x}: {inst.mnemonic} {inst.op_str}")
        print("--------------------------------------------------")

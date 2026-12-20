import pefile, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
img_base = pe.OPTIONAL_HEADER.ImageBase

with open(ga_path, 'rb') as f:
    dll = f.read()

# Let's search for calls from 0x1F498D0..0x1F4B330
start_rva = 0x1F498D0
end_rva = 0x1F4B330

import capstone
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

off = pe.get_offset_from_rva(start_rva)
code = dll[off:off + (end_rva - start_rva)]

calls = []
for i in cs.disasm(code, start_rva):
    if i.mnemonic in ['call', 'jmp']:
        calls.append((i.address, i.op_str))

# Let's count unique targets
from collections import Counter
targets = Counter([c[1] for c in calls])
print("Common call targets inside <TryStartRunner>d__143:MoveNext:")
for t, cnt in targets.most_common(20):
    print(f'  {t}: {cnt} times')

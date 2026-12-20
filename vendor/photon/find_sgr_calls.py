import pefile, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
img_base = pe.OPTIONAL_HEADER.ImageBase

with open(ga_path, 'rb') as f:
    dll = f.read()

# Let's search for calls in Fusion.Runtime that set StartGameResult
# In StartGameResult:
# Let's find any MethodInfo or function that takes StartGameResult (size 0x20 or struct)
# Or let's search for references to 0x8C1A80 (StartGameResult constructor)
target_va = img_base + 0x8C1A80
target_bytes = struct.pack('<Q', target_va)

pos = 0
matches = []
while True:
    idx = dll.find(target_bytes, pos)
    if idx == -1: break
    rva = pe.get_rva_from_offset(idx)
    print(f'Pointer to StartGameResult ctor at RVA: 0x{rva:X}')
    pos = idx + 1

# Also search for direct calls (E8 rel32) to 0x8C1A80
sec = None
for s in pe.sections:
    if s.Name.startswith(b'.text'):
        sec = s; break

code_start = sec.PointerToRawData
code_end = code_start + sec.Misc_VirtualSize
code_va = sec.VirtualAddress

calls = []
for p in range(code_start, code_end - 5):
    if dll[p] == 0xe8:
        rel = struct.unpack_from('<i', dll, p + 1)[0]
        cur_rva = code_va + (p - code_start)
        if cur_rva + 5 + rel == 0x8C1A80:
            calls.append(cur_rva)

print(f'Calls to StartGameResult ctor (0x8C1A80): {[hex(c) for c in calls]}')

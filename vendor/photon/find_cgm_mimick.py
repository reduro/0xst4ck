import pefile, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
img_base = pe.OPTIONAL_HEADER.ImageBase

with open(ga_path, 'rb') as f:
    dll = f.read()

target = b"Mimick.Fusion.dll\x00"
p = dll.find(target)
print("Mimick.Fusion.dll at:", hex(p))

p_rva = pe.get_rva_from_offset(p)
p_va = img_base + p_rva
print("VA:", hex(p_va))

ptr_bytes = struct.pack('<Q', p_va)
cgm_pos = 0
matches = []
while True:
    idx = dll.find(ptr_bytes, cgm_pos)
    if idx == -1: break
    matches.append(idx)
    cgm_pos = idx + 1

for m in matches:
    rva = pe.get_rva_from_offset(m)
    m_cnt = struct.unpack_from('<I', dll, m + 8)[0]
    m_ptr_va = struct.unpack_from('<Q', dll, m + 16)[0]
    m_ptr_rva = m_ptr_va - img_base
    print(f'CodeGenModule at RVA 0x{rva:X}: methodCount={m_cnt}, methodPointers at RVA 0x{m_ptr_rva:X}')
    # Let's inspect the methods in Mimick.Fusion
    # In <TryStartRunner>d__143: methodStart = 18674 (0x48F2)? Wait, or let's check relative to Mimick.Fusion!

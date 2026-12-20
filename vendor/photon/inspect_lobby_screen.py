import struct, pefile

meta_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat'
with open(meta_path, 'rb') as f:
    meta = f.read()

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
with open(ga_path, 'rb') as f:
    dll = f.read()

base = 0x1016dc
def get_str(idx):
    if idx == 0xffffffff or idx > len(meta): return ''
    p = base + idx
    end = meta.find(b'\x00', p)
    return meta[p:end].decode('ascii', errors='ignore')

# TypeDef for LobbyScreen at 0xead14e
td_bytes = meta[0xead14e : 0xead14e + 88]
u32s = struct.unpack('<22I', td_bytes[:88])
name = get_str(u32s[0])
ns = get_str(u32s[1])
print(f'TypeDef: {ns}.{name}')

# In Unity 6 TypeDef:
# offset 0x28 (approx): fieldStart, methodStart
# Let's inspect fields
method_start = u32s[13]
method_count = u32s[14]
field_start = u32s[11]
field_count = u32s[12]
print(f'method_start={method_start}, method_count={method_count}')
print(f'field_start={field_start}, field_count={field_count}')

method_base = 0x48dc40
stride = 32
base_rva = 0x3cf30b8
img_base = pe.OPTIONAL_HEADER.ImageBase

def get_method_rva(idx):
    off = pe.get_offset_from_rva(base_rva + idx * 8)
    va = struct.unpack_from('<Q', dll, off)[0]
    return va - img_base

print('--- LobbyScreen Methods ---')
for m_idx in range(method_start, method_start + method_count):
    m_name_idx = struct.unpack_from('<I', meta, method_base + m_idx * stride)[0]
    m_name = get_str(m_name_idx)
    rva = get_method_rva(m_idx)
    print(f'  [{m_idx}] {m_name:30s} RVA=0x{rva:X}')

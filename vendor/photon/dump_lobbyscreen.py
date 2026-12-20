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

method_base = 0x48dc40
stride = 32
base_rva = 0x3cf30b8
img_base = pe.OPTIONAL_HEADER.ImageBase

def get_method_rva(idx):
    off = pe.get_offset_from_rva(base_rva + idx * 8)
    va = struct.unpack_from('<Q', dll, off)[0]
    return va - img_base

# Find LobbyScreen method index range
f = 0x501ef0
m_idx = (f - method_base) // stride
print(f'Starting around method {m_idx}:')
for i in range(m_idx - 5, m_idx + 45):
    n_idx = struct.unpack_from('<I', meta, method_base + i * stride)[0]
    n = get_str(n_idx)
    rva = get_method_rva(i)
    print(f'  [{i}] {n:30s} RVA=0x{rva:X}')

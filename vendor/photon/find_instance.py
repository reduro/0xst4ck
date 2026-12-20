import pefile, struct

with open(r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat', 'rb') as f:
    meta = f.read()
pe = pefile.PE(r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll', fast_load=True)
with open(r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll', 'rb') as f: dll = f.read()

base_rva = 0x3cf30b8
img_base = pe.OPTIONAL_HEADER.ImageBase
str_base = 0x1016dc
method_base = 0x48dc40

def get_str(idx):
    if idx == 0xffffffff or idx >= len(meta): return ''
    p = str_base + idx
    end = meta.find(b'\x00', p)
    return meta[p:end].decode('ascii', errors='ignore')

def get_rva(idx):
    off = pe.get_offset_from_rva(base_rva + idx * 8)
    va = struct.unpack_from('<Q', dll, off)[0]
    return va - img_base

# Search for get_Instance in FusionNetworkService
for i in range(149218):
    u32s = struct.unpack_from('<8I', meta, method_base + i * 32)
    name = get_str(u32s[4])
    if 'instance' in name.lower():
        rva = get_rva(i)
        print(f'Method {i}: {name} RVA=0x{rva:X}')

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

# In GameAssembly, NetworkRunner methods are grouped together:
# StartGame: 0x875C80
# get_IsRunning: 0x87D110
# get_IsServerOrMasterClient: 0x87D130
# get_IsServer: 0x87D200
# get_IsSharedModeMasterClient: 0x87D290
# get_LocalPlayer: 0x87D430
# Let's inspect methods from 0x875000 to 0x87F000!

nr_methods = []
for i in range(149218):
    rva = get_rva(i)
    if 0x870000 <= rva <= 0x880000:
        u32s = struct.unpack_from('<8I', meta, method_base + i * 32)
        name = get_str(u32s[4])
        nr_methods.append((rva, i, name))

nr_methods.sort()
print(f"Found {len(nr_methods)} methods in NetworkRunner range:")
for rva, i, name in nr_methods:
    print(f'  RVA 0x{rva:X} [{i}]: {name}')

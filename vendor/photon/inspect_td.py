import struct

meta_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat'
with open(meta_path, 'rb') as f:
    meta = f.read()

str_table_off = 0x1016dc
def get_str(idx):
    if idx == 0xffffffff or idx > 3000000: return 'null'
    p = str_table_off + idx
    end = meta.find(b'\x00', p)
    return meta[p:end].decode('utf-8', errors='ignore')

# Inspect <TryStartRunner>d__143 fields
tsr_off = 0xfdd60e
name_idx, ns_idx = struct.unpack_from('<II', meta, tsr_off)
print(f'TSR TypeDef at {hex(tsr_off)}: name="{get_str(name_idx)}" ns="{get_str(ns_idx)}"')

# Let's inspect the layout of Il2CppTypeDefinition in Unity 6000 (82 bytes):
# Let's print raw 2-byte and 4-byte fields of TSR
raw_u32 = struct.unpack_from('<20I', meta, tsr_off)
for i, v in enumerate(raw_u32):
    print(f'u32[{i}] (+{i*4:02x}): {v} (0x{v:x})')

# Let's also check FusionNetworkService raw_u32:
print('--- FusionNetworkService ---')
fns_u32 = struct.unpack_from('<20I', meta, 0xfdd660)
for i, v in enumerate(fns_u32):
    print(f'u32[{i}] (+{i*4:02x}): {v} (0x{v:x})')

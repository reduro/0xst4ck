import pefile, struct

with open(r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat', 'rb') as f:
    meta = f.read()

str_base = 0x1016dc
field_base = 0x9151B0 # Table 12 in parse_meta_hdr: off=0x009151B0, size=0x00115338

def get_str(idx):
    if idx == 0xffffffff or idx >= len(meta): return ''
    p = str_base + idx
    end = meta.find(b'\x00', p)
    return meta[p:end].decode('ascii', errors='ignore')

# TypeDef for LobbyScreen at 0xEAD14E
# In TypeDefinition struct:
# u16[15] is field_start? Let's check
td_bytes = meta[0xEAD14E : 0xEAD14E + 88]
u16s = struct.unpack('<44H', td_bytes)
print("u16s:", [f'{i}: {hex(v)}' for i, v in enumerate(u16s[:25])])

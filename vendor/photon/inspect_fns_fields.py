import pefile, struct

with open(r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat', 'rb') as f:
    meta = f.read()

str_base = 0x1016dc
def get_str(idx):
    if idx == 0xffffffff or idx >= len(meta): return ''
    p = str_base + idx
    end = meta.find(b'\x00', p)
    return meta[p:end].decode('ascii', errors='ignore')

# Search for "FusionNetworkService" in metadata
p_fns = meta.find(b'FusionNetworkService\x00') - str_base
target = struct.pack('<I', p_fns)
pos = 0
while True:
    pos = meta.find(target, pos)
    if pos == -1: break
    ns_idx = struct.unpack_from('<I', meta, pos + 4)[0]
    ns = get_str(ns_idx)
    if ns == "Mimick.FusionNet":
        print(f'FusionNetworkService at 0x{pos:X}: ns="{ns}"')
        u16s = struct.unpack_from('<40H', meta, pos)
        f_start = u16s[15]
        f_count = u16s[14]
        print(f'  field_start={f_start}, field_count={f_count}')
        # In Table 11 (fields): off=0x00040CEC
        field_base = 0x40CEC # Wait, from header Table 11
        for i in range(f_start, f_start + f_count):
            p = 0x8C6F30 + i * 8 # Field definitions table
            # Let's inspect
    pos += 1

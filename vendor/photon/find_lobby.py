import struct

meta_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat'
with open(meta_path, 'rb') as f:
    meta = f.read()

base = 0x1016dc
def get_str(idx):
    if idx == 0xffffffff or idx > len(meta): return ''
    p = base + idx
    end = meta.find(b'\x00', p)
    return meta[p:end].decode('ascii', errors='ignore')

p_ls = meta.find(b'LobbyScreen\x00') - base
packed = struct.pack('<I', p_ls)
pos = 0
while True:
    p = meta.find(packed, pos)
    if p == -1: break
    ns_idx = struct.unpack_from('<I', meta, p + 4)[0]
    ns = get_str(ns_idx)
    print(f'Match at {hex(p)}: ns="{ns}"')
    pos = p + 1

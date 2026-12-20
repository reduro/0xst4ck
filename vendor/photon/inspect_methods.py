import struct

meta_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat'
with open(meta_path, 'rb') as f:
    meta = f.read()

# Let's search for "MoveNext" in string table
str_table_off = 0x1016dc
def get_str(idx):
    if idx == 0xffffffff or idx > 3000000: return 'null'
    p = str_table_off + idx
    end = meta.find(b'\x00', p)
    return meta[p:end].decode('utf-8', errors='ignore')

# Method definitions table in header
# In v31 header:
# 0x20: events, 0x28: properties, 0x30: methods
m_off = struct.unpack_from('<I', meta, 0x30)[0]
m_cnt = struct.unpack_from('<I', meta, 0x34)[0]
print(f'Methods table: offset={hex(m_off)}, size={m_cnt}')

# Let's inspect MethodDefinition structure. Usually 24 or 32 or 40 bytes.
# nameIndex is first uint32
# Let's search for "MoveNext" in methods table
for stride in [20, 24, 28, 32, 36, 40]:
    cnt = m_cnt // stride
    matches = 0
    for i in range(min(500, cnt)):
        nidx = struct.unpack_from('<I', meta, m_off + i * stride)[0]
        s = get_str(nidx)
        if s == 'MoveNext':
            matches += 1
    if matches > 0:
        print(f'Stride {stride}: found {matches} MoveNext in first 500 methods!')

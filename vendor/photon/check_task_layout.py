import pefile, struct

meta_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat'
with open(meta_path, 'rb') as f:
    meta = f.read()

# Search for "Task`1\x00" in metadata
p = meta.find(b"Task`1\x00")
print("Task`1 at:", hex(p))

str_table_off = 0x1016dc
s_idx = p - str_table_off
print("s_idx:", hex(s_idx))

# Search for TypeDef
pattern = struct.pack('<I', s_idx)
pos = 0
while True:
    p = meta.find(pattern, pos)
    if p == -1: break
    print("TypeDef match at:", hex(p))
    pos = p + 1

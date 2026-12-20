import pefile, struct

meta_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat'
with open(meta_path, 'rb') as f:
    meta = f.read()

str_table_off = 0x1016dc
s_idx = 0x1f8e01 - str_table_off
print("s_idx for StartGameResult:", hex(s_idx), s_idx)

# Search for s_idx in TypeDefinitions
pattern = struct.pack('<I', s_idx)
pos = 0
while True:
    p = meta.find(pattern, pos)
    if p == -1: break
    print("TypeDef match at:", hex(p))
    pos = p + 1

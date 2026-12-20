import pefile, struct

meta_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat'
with open(meta_path, 'rb') as f:
    meta = f.read()

# Let's find all images (assemblies) in global-metadata.dat
# In header:
# 0x0: magic, 0x4: version
# image table is at header field 1 (at 0x8): offset=0x17c, count=157976?
# Or let's search for string ".dll\x00" in metadata strings
str_table_off = 0x1016dc
def get_str(idx):
    if idx == 0xffffffff or idx > 3000000: return 'null'
    p = str_table_off + idx
    end = meta.find(b'\x00', p)
    return meta[p:end].decode('utf-8', errors='ignore')

import re
dll_matches = [m.start() for m in re.finditer(rb'[A-Za-z0-9_.]+\.dll\x00', meta)]
print("DLLs found in metadata:")
for m in dll_matches:
    end = meta.find(b'\x00', m)
    dll_name = meta[m:end].decode('ascii', errors='ignore')
    print(f'  {dll_name} at {hex(m)}')

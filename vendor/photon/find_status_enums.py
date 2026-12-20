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

# Search for strings around "Disconnected" or "Status"
import re
for m in re.finditer(rb'(Connected|Connecting|Disconnected|Starting|Hosting|InRoom|Lobby)\x00', meta):
    idx = m.start() - str_table_off
    if 0 <= idx < 3000000:
        print(f'Match at meta offset {hex(m.start())}: {m.group(0).decode("ascii", errors="ignore")}')

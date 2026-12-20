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

# Find "NetworkRunner" string
p_nr = meta.find(b'NetworkRunner\x00') - str_base
target = struct.pack('<I', p_nr)
pos = 0
while True:
    pos = meta.find(target, pos)
    if pos == -1: break
    ns_idx = struct.unpack_from('<I', meta, pos + 4)[0]
    ns = get_str(ns_idx)
    if ns == "Fusion":
        print(f'NetworkRunner at 0x{pos:X}: ns="{ns}"')
        # Inspect u16s of TypeDefinition
        u16s = struct.unpack_from('<40H', meta, pos)
        m_start = u16s[13]
        m_count = u16s[12]
        print(f'  method_start={m_start}, method_count={m_count}')
        for i in range(m_start, m_start + m_count):
            u32s = struct.unpack_from('<8I', meta, method_base + i * 32)
            name = get_str(u32s[4])
            rva = get_rva(i)
            print(f'    [{i}] {name:35s} RVA=0x{rva:X}')
    pos += 1

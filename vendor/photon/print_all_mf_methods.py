import pefile, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
img_base = pe.OPTIONAL_HEADER.ImageBase

with open(ga_path, 'rb') as f:
    dll = f.read()

m_cnt = 378
m_ptr_rva = 0x48F2C50
off = pe.get_offset_from_rva(m_ptr_rva)

print(f"--- 378 Methods of Mimick.Fusion.dll ---")
for i in range(m_cnt):
    q = struct.unpack_from('<Q', dll, off + i * 8)[0]
    rva = q - img_base
    print(f'[{i:3d}] RVA: 0x{rva:07X}')

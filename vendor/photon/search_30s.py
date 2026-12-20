import pefile, struct, capstone

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
img_base = pe.OPTIONAL_HEADER.ImageBase

with open(ga_path, 'rb') as f:
    dll = f.read()

# Let's inspect each of the 378 methods
# Check if method contains float 30.0f (0x41f00000) or calls to LogWarning
# In IEEE 754 float: 30.0f is 0x41F00000 (bytes: 00 00 F0 41)
target_float_30 = struct.pack('<f', 30.0)

# Check all 378 methods
m_cnt = 378
m_ptr_rva = 0x48F2C50
off = pe.get_offset_from_rva(m_ptr_rva)

methods = []
for i in range(m_cnt):
    q = struct.unpack_from('<Q', dll, off + i * 8)[0]
    rva = q - img_base
    methods.append((i, rva))

# Sort methods by RVA to determine method lengths
sorted_methods = sorted(methods, key=lambda x: x[1])

print("Searching methods of Mimick.Fusion.dll...")
for idx, (orig_i, rva) in enumerate(sorted_methods):
    if rva == 0 or rva > pe.OPTIONAL_HEADER.SizeOfImage: continue
    # estimate size
    if idx + 1 < len(sorted_methods):
        next_rva = sorted_methods[idx + 1][1]
        sz = min(next_rva - rva, 0x5000)
    else:
        sz = 0x1000
    
    m_off = pe.get_offset_from_rva(rva)
    code = dll[m_off : m_off + sz]
    
    # Check for target_float_30 or string references
    # Also disassemble and look for "Entree" or LogWarning
    if target_float_30 in code:
        print(f'Method [{orig_i}] at RVA 0x{rva:X} (sz={sz}) CONTAINS 30.0f!')

    # Check for text like "30s" or "On referme" if any
    if b'30s' in code or b'abandon' in code:
        print(f'Method [{orig_i}] at RVA 0x{rva:X} CONTAINS text!')

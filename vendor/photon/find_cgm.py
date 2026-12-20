import pefile, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
img_base = pe.OPTIONAL_HEADER.ImageBase

with open(ga_path, 'rb') as f:
    dll = f.read()

# Find string "Assembly-CSharp.dll"
target = b"Assembly-CSharp.dll\x00"
p = dll.find(target)
print("Assembly-CSharp.dll at:", hex(p))

p_rva = pe.get_rva_from_offset(p)
p_va = img_base + p_rva
print("VA:", hex(p_va))

# In CodeGenModule struct:
# const char* moduleName; (8 bytes pointer)
# uint32_t methodPointerCount;
# const Il2CppMethodPointer* methodPointers;
# ...
# Let's search for pointer to moduleName:
ptr_bytes = struct.pack('<Q', p_va)
cgm_pos = 0
matches = []
while True:
    idx = dll.find(ptr_bytes, cgm_pos)
    if idx == -1: break
    matches.append(idx)
    cgm_pos = idx + 1

for m in matches:
    rva = pe.get_rva_from_offset(m)
    # Check methodPointerCount at m+8
    m_cnt = struct.unpack_from('<I', dll, m + 8)[0]
    # Check methodPointers pointer at m+16
    m_ptr_va = struct.unpack_from('<Q', dll, m + 16)[0]
    m_ptr_rva = m_ptr_va - img_base
    print(f'CodeGenModule at RVA 0x{rva:X}: methodCount={m_cnt}, methodPointers at RVA 0x{m_ptr_rva:X}')
    if 1000 < m_cnt < 100000 and 0x1000 < m_ptr_rva < pe.OPTIONAL_HEADER.SizeOfImage:
        print(f'  FOUND Assembly-CSharp CodeGenModule!')
        # Let's look up method 18674:
        # In <TryStartRunner>d__143: methodStart = 18674 (0x48F2)
        idx_tsr = 18674
        if idx_tsr < m_cnt:
            fn_ptr_va = struct.unpack_from('<Q', dll, pe.get_offset_from_rva(m_ptr_rva + idx_tsr * 8))[0]
            fn_rva = fn_ptr_va - img_base
            print(f'  Method 18674 (<TryStartRunner>d__143:MoveNext): RVA = 0x{fn_rva:X}')
            fn_ptr_va2 = struct.unpack_from('<Q', dll, pe.get_offset_from_rva(m_ptr_rva + (idx_tsr + 1) * 8))[0]
            fn_rva2 = fn_ptr_va2 - img_base
            print(f'  Method 18675 (<TryStartRunner>d__143:SetStateMachine): RVA = 0x{fn_rva2:X}')

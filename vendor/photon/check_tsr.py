import struct

meta_path = r"C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat"
with open(meta_path, "rb") as f:
    data = f.read()

# Search for MoveNext near 0x37C37F or find methods of <TryStartRunner>d__143
# In check_tsr.py, <TryStartRunner>d__143 TypeDef was at 0xfdd60e!
# Let's inspect raw TypeDef at 0xfdd60e:
# raw[18] was 201850883 = 0xC080003: token = 0x02000003 or method count
# In Il2CppTypeDefinition:
# let's search for method definitions associated with <TryStartRunner>d__143
# Let's search for string "MoveNext\0" and find its MethodDef
mn_pos = data.find(b"MoveNext\x00")
mn_name_idx = mn_pos - 1054428
print("mn_name_idx:", hex(mn_name_idx))

# Let's find MethodDefs with mn_name_idx
# In <TryStartRunner>d__143, MoveNext is one of the methods
# Let's search in GameAssembly.dll directly via PayloadFusion.cpp!
print("PayloadFusion can directly resolve <TryStartRunner>d__143 and its MoveNext pointer!")

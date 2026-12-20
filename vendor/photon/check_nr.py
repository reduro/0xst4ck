import pefile, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
img_base = pe.OPTIONAL_HEADER.ImageBase

with open(ga_path, 'rb') as f:
    dll = f.read()

# Let's search for "StartGameResult" or "StartGame" in global-metadata.dat
meta_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat'
with open(meta_path, 'rb') as f:
    meta = f.read()

p = meta.find(b"StartGameResult\x00")
print("StartGameResult at:", hex(p))

# What methods does NetworkRunner have?
# In Fusion.Runtime:
# Let's search for string "NetworkRunner\x00"
p_nr = meta.find(b"NetworkRunner\x00")
print("NetworkRunner at:", hex(p_nr))

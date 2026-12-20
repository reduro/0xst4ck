meta_path = r"C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat"
with open(meta_path, "rb") as f:
    data = f.read()

idx = data.find(b"OnPlayerJoined\x00")
print("OnPlayerJoined at", hex(idx))
print(data[idx:idx+200])

import struct

meta_path = r"C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat"
with open(meta_path, "rb") as f:
    data = f.read()

raw = struct.unpack_from("<12I", data, 0x86fe50)
for i, v in enumerate(raw):
    print(f"[{i}]: {v} (0x{v:X})")

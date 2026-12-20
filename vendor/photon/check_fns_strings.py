import struct

meta_path = r"C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat"
with open(meta_path, "rb") as f:
    data = f.read()

# Let's search for method names that contain "Runner" or "Room" or "Host" in metadata strings
import re
matches = [m.start() for m in re.finditer(rb"[A-Za-z0-9_]{3,40}\x00", data[0x37b800:0x37d000])]
strings = []
for m in matches:
    pos = 0x37b800 + m
    end = data.find(b"\x00", pos)
    s = data[pos:end].decode("ascii", errors="ignore")
    if len(s) > 3:
        strings.append(s)

print("Strings near FusionNetworkService:")
for s in strings:
    print(" ", s)

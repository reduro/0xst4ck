import clr
from System.Reflection import Assembly, BindingFlags

asm = Assembly.LoadFrom(r"C:\Program Files (x86)\Steam\steamapps\common\REPO\REPO_Data\Managed\Facepunch.Steamworks.Win64.dll")
t = asm.GetType("Steamworks.ISteamMatchmaking")
m = t.GetMethod("_CreateLobby", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static)
print("_CreateLobby:", m)
if m:
    body = m.GetMethodBody()
    il = list(body.GetILAsByteArray())
    print("IL:", " ".join(f"{b:02X}" for b in il))
    mod = asm.ManifestModule
    for b in range(len(il)-4):
        tok = il[b] | (il[b+1]<<8) | (il[b+2]<<16) | (il[b+3]<<24)
        try:
            mem = mod.ResolveMember(tok)
            print(f"offset {b}: 0x{tok:08X} -> {mem.DeclaringType.FullName}.{mem.Name}")
        except:
            pass

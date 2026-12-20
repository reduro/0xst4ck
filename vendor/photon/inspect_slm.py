import clr
from System.Reflection import Assembly, BindingFlags

asm = Assembly.LoadFrom(r"C:\Program Files (x86)\Steam\steamapps\common\REPO\REPO_Data\Managed\Assembly-CSharp.dll")
t = asm.GetType("SteamLobbyManager")
m = t.GetMethod("OnLobbyEntered", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance)
print("OnLobbyEntered IL:")
body = m.GetMethodBody()
il = list(body.GetILAsByteArray())
mod = asm.ManifestModule
for b in range(len(il)-4):
    tok = il[b] | (il[b+1]<<8) | (il[b+2]<<16) | (il[b+3]<<24)
    if (tok >> 24) in (0x06, 0x0A, 0x04):
        try:
            mem = mod.ResolveMember(tok)
            print(f"offset {b}: 0x{tok:08X} -> {mem.DeclaringType.FullName}.{mem.Name}")
        except:
            pass

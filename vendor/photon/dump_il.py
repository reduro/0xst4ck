import clr
from System.Reflection import Assembly, BindingFlags

asm = Assembly.LoadFrom(r"C:\Program Files (x86)\Steam\steamapps\common\REPO\REPO_Data\Managed\Assembly-CSharp.dll")
t = asm.GetType("SteamLobbyManager+<HostLobby>d__20")
m = t.GetMethod("MoveNext", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance)
body = m.GetMethodBody()
il = list(body.GetILAsByteArray())
print("IL length:", len(il))
print("IL bytes (hex):", " ".join(f"{b:02X}" for b in il))

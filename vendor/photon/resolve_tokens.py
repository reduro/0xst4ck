import clr
from System.Reflection import Assembly

asm = Assembly.LoadFrom(r"C:\Program Files (x86)\Steam\steamapps\common\REPO\REPO_Data\Managed\Assembly-CSharp.dll")
mod = asm.ManifestModule

tokens = [0x0A000700, 0x0A0014E9, 0x0A0014EA, 0x0A0014EB, 0x0A0014EC, 0x0A0014ED, 0x0A0014EE, 0x0A0014D9, 0x0A0014DC, 0x0A0014DA, 0x0A0014DB]
for tok in tokens:
    try:
        member = mod.ResolveMember(tok)
        print(f"0x{tok:08X} -> {member.DeclaringType.FullName}.{member.Name}")
    except Exception as e:
        print(f"0x{tok:08X} -> {e}")

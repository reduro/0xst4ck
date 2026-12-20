path = r'C:\Serveur\clemtout-launcher-v2\src-tauri\src\scanner.rs'
with open(path, 'r', encoding='utf-8') as f:
    text = f.read()

text = text.replace(
    'b"punvoiceclient",',
    'b"punvoiceclient",\n    b"photonclient",\n    b"fusion.runtime",\n    b"fusion.realtime",\n    b"mimick.fusion",\n    b"nanosockets",'
)

text = text.replace(
    'if file_name == "global-metadata.dat" || file_name == "assembly-csharp.dll" || file_name == "assembly-csharp-firstpass.dll" {',
    'if file_name == "global-metadata.dat" || file_name == "scriptingassemblies.json" || file_name == "assembly-csharp.dll" || file_name == "assembly-csharp-firstpass.dll" {'
)

with open(path, 'w', encoding='utf-8') as f:
    f.write(text)

print('scanner.rs updated')

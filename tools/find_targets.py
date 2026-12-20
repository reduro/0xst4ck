import pefile
import re

with open(r"C:\Program Files (x86)\Steam\steamclient64.dll", "rb") as f:
    dll_data = f.read()

pe = pefile.PE(data=dll_data)
for s in pe.sections:
    name = s.Name.decode(errors='ignore').strip('\x00')
    if name == '.text':
        text_section = s
        break

text_bytes = dll_data[text_section.PointerToRawData : text_section.PointerToRawData + text_section.SizeOfRawData]
text_va = text_section.VirtualAddress

# Let's search strings in .rdata for "SpawnProcess" or "GetAppIDForCurrentPipe" or "ProcessPendingLicenseUpdates"
for s in pe.sections:
    name = s.Name.decode(errors='ignore').strip('\x00')
    if name == '.rdata':
        rdata_bytes = dll_data[s.PointerToRawData : s.PointerToRawData + s.SizeOfRawData]
        rdata_va = s.VirtualAddress
        for target in [b'SpawnProcess', b'GetAppIDForCurrentPipe', b'ProcessPendingLicenseUpdates', b'SendCallbackToPipe']:
            for m in re.finditer(re.escape(target), rdata_bytes):
                print(f"String '{target.decode()}' at rdata {hex(rdata_va + m.start())}")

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

# In Hooks_CallBack.cpp:
# HOOK_FUNC(SendCallbackToPipe, bool, void* pPipe, int32 iPipe, uint8* pubMsg, int32 cubMsg)
# Let's search strings for SendCallback or Pipe
for s in pe.sections:
    name = s.Name.decode(errors='ignore').strip('\x00')
    if name == '.rdata':
        rdata = dll_data[s.PointerToRawData : s.PointerToRawData + s.SizeOfRawData]
        for m in re.finditer(b'SendCallbackToPipe', rdata):
            print(f"String 'SendCallbackToPipe' at {hex(s.VirtualAddress + m.start())}")
        for m in re.finditer(b'PostCallbackToPipe', rdata):
            print(f"String 'PostCallbackToPipe' at {hex(s.VirtualAddress + m.start())}")

import pefile
import struct
import capstone

pe = pefile.PE(r"C:\Program Files (x86)\Steam\steamclient64.dll")

target_rva = 0x13a0918

for section in pe.sections:
    name = section.Name.decode(errors='ignore').strip('\x00')
    if name == '.text':
        text_data = pe.get_data(section.VirtualAddress, section.Misc_VirtualSize)
        text_va = section.VirtualAddress
        break

# Look for RIP-relative references: lea rdx, [rip + disp] where (instr_addr + 7 + disp) == target_rva
print("Searching for references to SpawnProcess string...")
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

for i in range(len(text_data) - 7):
    # Check if instruction is lea reg, [rip + disp]
    # 48 8D 15 / 48 8D 0D / etc.
    b = text_data[i:i+7]
    if b[0] == 0x48 and b[1] == 0x8D:
        disp = struct.unpack_from('<i', b, 3)[0]
        cur_rva = text_va + i
        target = cur_rva + 7 + disp
        if target == target_rva:
            print(f"Found reference to SpawnProcess at RVA {hex(cur_rva)}")
            # Disassemble around this
            for instr in md.disasm(text_data[max(0, i-30):i+50], max(0, cur_rva-30)):
                print(f"  {hex(instr.address)}: {instr.mnemonic} {instr.op_str}")

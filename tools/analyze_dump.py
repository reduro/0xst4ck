import struct
import glob
import os

dumps = glob.glob(r'C:\Program Files (x86)\Steam\dumps\crash_steam.exe_*.dmp')
dumps.sort(key=os.path.getmtime, reverse=True)
latest = dumps[0]

with open(latest, 'rb') as f:
    data = f.read()

sig, ver, streams, stream_dir_rva, checksum, time_date = struct.unpack_from('<4sIIIII', data, 0)

modules = []
thread_list = []
exception_info = None

for i in range(streams):
    stype, size, rva = struct.unpack_from('<III', data, stream_dir_rva + i * 12)
    if stype == 6: # ExceptionStream
        tid, _, exp_code, exp_flags, exp_record, exp_addr = struct.unpack_from('<IIIIQQ', data, rva)
        # CONTEXT record descriptor
        ctx_size, ctx_rva = struct.unpack_from('<II', data, rva + 32)
        exception_info = (tid, exp_code, exp_addr, ctx_rva, ctx_size)
    elif stype == 4: # ModuleListStream
        num_mods = struct.unpack_from('<I', data, rva)[0]
        for m in range(num_mods):
            offset = rva + 4 + m * 108
            base, msize, _, _, name_rva = struct.unpack_from('<QIIII', data, offset)
            name_len = struct.unpack_from('<I', data, name_rva)[0]
            name = data[name_rva+4:name_rva+4+name_len].decode('utf-16le', errors='ignore')
            modules.append((base, base + msize, name))
    elif stype == 3: # ThreadListStream
        num_threads = struct.unpack_from('<I', data, rva)[0]
        for t in range(num_threads):
            offset = rva + 4 + t * 48
            tid, sus_count, pri_class, pri, teb, stack_base, stack_size, stack_rva, ctx_size, ctx_rva = struct.unpack_from('<IIIIQQIIII', data, offset)
            thread_list.append((tid, stack_base, stack_size, stack_rva, ctx_rva, ctx_size))

def find_mod(addr):
    for base, end, name in modules:
        if base <= addr < end:
            return f"{os.path.basename(name)}+{hex(addr - base)}"
    return hex(addr)

if exception_info:
    tid, code, addr, ctx_rva, ctx_size = exception_info
    print(f"Exception on TID {tid}: {hex(code)} at {find_mod(addr)}")
    
    # Read CONTEXT structure for x64
    # On x64:
    # ContextFlags at 0x30
    # Rip at 0xF8
    # Rsp at 0x98
    # Rbp at 0xA0
    # Registers: Rax (0x78), Rcx (0x80), Rdx (0x88), Rbx (0x90), Rsp (0x98), Rbp (0xA0), Rsi (0xA8), Rdi (0xB0)
    # R8-R15 (0xB8 - 0xF0)
    rip = struct.unpack_from('<Q', data, ctx_rva + 0xF8)[0]
    rsp = struct.unpack_from('<Q', data, ctx_rva + 0x98)[0]
    rcx = struct.unpack_from('<Q', data, ctx_rva + 0x80)[0]
    rdx = struct.unpack_from('<Q', data, ctx_rva + 0x88)[0]
    rax = struct.unpack_from('<Q', data, ctx_rva + 0x78)[0]
    print(f"RIP: {find_mod(rip)}  RSP: {hex(rsp)}  RAX: {hex(rax)}  RCX: {hex(rcx)}  RDX: {hex(rdx)}")

    # Let's inspect the stack!
    # Find matching thread to get stack memory
    for t_tid, s_base, s_size, s_rva, _, _ in thread_list:
        if t_tid == tid:
            print(f"Stack memory: base={hex(s_base)} size={s_size}")
            stack_bytes = data[s_rva:s_rva+s_size]
            # Search stack for return addresses
            print("Callstack (heuristic scan from stack):")
            for i in range(0, min(len(stack_bytes), 4096), 8):
                val = struct.unpack_from('<Q', stack_bytes, i)[0]
                for base, end, name in modules:
                    if base <= val < end:
                        print(f"  [{hex(s_base + i)}] -> {os.path.basename(name)}+{hex(val - base)}")
                        break
            break

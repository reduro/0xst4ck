import pefile, struct

ga_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\GameAssembly.dll'
pe = pefile.PE(ga_path, fast_load=True)
img_base = pe.OPTIONAL_HEADER.ImageBase

with open(ga_path, 'rb') as f:
    dll = f.read()

# RVA 0x471BC98:
off = pe.get_offset_from_rva(0x471BC98)
val = struct.unpack_from('<Q', dll, off)[0]
print(f'Value at 0x471BC98: {hex(val)}')

# What is 0xa33e30?
# In 0xa33e30: AsyncTaskMethodBuilder<T>.Start<TStateMachine>(ref TStateMachine stateMachine)
# In AsyncTaskMethodBuilder.Start, it calls stateMachine.MoveNext()!
# The state machine type info is passed or its MoveNext is called!

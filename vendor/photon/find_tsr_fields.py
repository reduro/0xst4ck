import struct

meta_path = r'C:\Program Files (x86)\Steam\steamapps\common\Mimic Party\Mimic Party_Data\il2cpp_data\Metadata\global-metadata.dat'
with open(meta_path, 'rb') as f:
    meta = f.read()

str_table_off = 0x1016dc
def get_str(idx):
    if idx == 0xffffffff or idx > 3000000: return 'null'
    p = str_table_off + idx
    end = meta.find(b'\x00', p)
    return meta[p:end].decode('utf-8', errors='ignore')

# In v31 header:
# 0x60: fieldsOffset, fieldsSize
f_off = struct.unpack_from('<I', meta, 0x60)[0]
f_cnt = struct.unpack_from('<I', meta, 0x64)[0]
print(f'Fields table: offset={hex(f_off)}, count={f_cnt}')

# Let's inspect fields of <TryStartRunner>d__143
# In TSR TypeDef at 0xfdd60e:
# Field start and field count:
# Let's check which u32 in TSR TypeDef corresponds to field start
raw_u32 = struct.unpack_from('<20I', meta, 0xfdd60e)
# In Unity 6000 TypeDef:
# let's test where fieldStart / fieldCount are
# Usually FieldDefinition is 12 or 16 bytes: nameIndex(4), typeIndex(4)...
for f_stride in [8, 12, 16, 20]:
    cnt = f_cnt // f_stride
    # Search for field names of TSR state machine: <>1__state, <>t__builder, args, etc.
    for i in range(cnt):
        nidx = struct.unpack_from('<I', meta, f_off + i * f_stride)[0]
        s = get_str(nidx)
        if s == '<>1__state':
            # Found field table stride!
            print(f'Found <>1__state with field stride {f_stride} at field index {i}!')
            # Print next 20 fields
            for j in range(i, min(cnt, i + 30)):
                fn = get_str(struct.unpack_from('<I', meta, f_off + j * f_stride)[0])
                print(f'  Field {j}: {fn}')
            break

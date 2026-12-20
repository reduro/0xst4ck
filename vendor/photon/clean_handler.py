import os

path = r'E:\photon\Loader\LuxonCore\src\handler_base.cpp'
with open(path, 'r', encoding='utf-8') as f:
    lines = f.readlines()

new_lines = []
for line in lines:
    if '[trace]' in line:
        continue
    # also skip the continuation line if line before was HandleENetCommand or decoded message
    if 'cmd.header.channel_id, cmd.header.flags, payload.size());' in line:
        continue
    if 'message.index(), message.encrypted);' in line:
        continue
    if 'req->operation_code, req->parameters.size());' in line:
        continue
    new_lines.append(line)

with open(path, 'w', encoding='utf-8') as f:
    f.writelines(new_lines)
print('handler_base.cpp cleaned successfully')

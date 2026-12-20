import gzip, json
with gzip.open(r'C:\Users\clemc\AppData\LocalLow\Unity\CrashReports\CrashReport2026-11-02_190509698.json.gz') as f:
    d = json.load(f)
nc = d['native_crash']
for t in nc.get('threads', []):
    if t.get('crashed'):
        print('Thread:', t['number'], t['name'])
        for frame in t['frames']:
            print(f"{frame.get('image_name')}!0x{frame.get('relative_pc',0):x} {frame.get('managed_frame_desc','')}")

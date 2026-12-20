import json

with open(r'C:\Users\clemc\.gemini\antigravity\brain\e26ad5e5-0647-4a4d-b8da-d7eb8d8fa493\.system_generated\logs\transcript_full.jsonl', 'r', encoding='utf-8') as f:
    for line in f:
        for s in range(2885, 2893):
            if f'"step_index":{s},' in line:
                obj = json.loads(line)
                print(f"=== STEP {s} ===")
                if 'thinking' in obj:
                    print("Thinking:", obj.get('thinking')[:300])
                if 'tool_calls' in obj:
                    print("Tool calls:", obj.get('tool_calls'))
                if 'content' in obj and obj.get('content'):
                    print("Content:", obj.get('content')[:300])

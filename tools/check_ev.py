import subprocess
import json

ps_cmd = """
Get-WinEvent -FilterHashtable @{LogName='Application'; ProviderName='Application Error'} -MaxEvents 5 | ForEach-Object {
    [PSCustomObject]@{
        TimeCreated = $_.TimeCreated.ToString('o')
        Message = $_.Message
    }
} | ConvertTo-Json
"""

res = subprocess.run(["powershell", "-NoProfile", "-Command", ps_cmd], capture_output=True, text=True)
print(res.stdout)

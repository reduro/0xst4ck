import shutil
import os

src = r'C:\Serveur\clemtout-launcher-v2\src-tauri\target\release\clemtout-launcher.exe'
dst = r'C:\Users\clemc\AppData\Local\Programs\ClemtoutLauncher\Clemtout-Launcher.exe'

if os.path.exists(src):
    shutil.copy2(src, dst)
    print(f'Copied {src} -> {dst} successfully, size: {os.path.getsize(dst)}')
else:
    print('src does not exist')

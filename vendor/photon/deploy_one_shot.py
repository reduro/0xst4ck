import os
import shutil
import zipfile
import subprocess

build_dir = r"E:\photon\Loader\build\Release"
loader_root = r"E:\photon\Loader"
launcher_root = r"C:\Serveur\clemtout-launcher-v2"
launcher_tools = r"C:\Serveur\clemtout-launcher-v2\tools\photon"
installed_root = os.path.expandvars(r"%LOCALAPPDATA%\Programs\ClemtoutLauncher")
installed_tools = os.path.join(installed_root, "tools", "photon")

print("0. Syncing newly compiled Clemtout-Launcher.exe...")
cargo_exe = os.path.join(launcher_root, "src-tauri", "target", "release", "clemtout-launcher.exe")
if os.path.exists(cargo_exe):
    dst_exe = os.path.join(launcher_root, "Clemtout-Launcher.exe")
    try:
        shutil.copy2(cargo_exe, dst_exe)
    except PermissionError:
        bak = dst_exe + ".old"
        if os.path.exists(bak):
            try: os.remove(bak)
            except: pass
        try:
            os.rename(dst_exe, bak)
            shutil.copy2(cargo_exe, dst_exe)
        except Exception as ex:
            print(f"  Could not copy {dst_exe}: {ex}")
    print(f"  Copied {cargo_exe} -> {dst_exe}")

files_to_sync = [
    "Payload.dll",
    "SteamBridge.exe",
    "Loader.exe",
    "steam_api64.dll",
    "config.yml"
]

print("1. Syncing photon tools binaries...")
destinations = [loader_root, launcher_tools]

luxon_src = os.path.join(build_dir, "luxon_server.exe")
if not os.path.exists(luxon_src):
    luxon_src = os.path.join(r"E:\photon\Loader\build\LuxonCore\Release", "luxon_server.exe")
if os.path.exists(luxon_src):
    files_to_sync.append("luxon_server.exe")

for dest in destinations:
    os.makedirs(dest, exist_ok=True)
    for fname in files_to_sync:
        src = os.path.join(build_dir, fname)
        if not os.path.exists(src):
            src = os.path.join(loader_root, fname)
        if os.path.exists(src):
            dst = os.path.join(dest, fname)
            try:
                shutil.copy2(src, dst)
            except PermissionError:
                # File is locked, rename it then copy
                old_dst = dst + ".old"
                if os.path.exists(old_dst):
                    try: os.remove(old_dst)
                    except: pass
                try:
                    os.rename(dst, old_dst)
                    shutil.copy2(src, dst)
                except Exception as ex:
                    print(f"  FAILED to replace {dst}: {ex}")
            print(f"  Copied {fname} -> {dest}")
        else:
            print(f"  WARNING: {src} not found!")

print("2. Cleaning stale session files...")
stale_files = [
    r"C:\Users\Public\bridge_lobby.txt",
    r"C:\Users\Public\bridge_cmd.txt",
    r"C:\Users\Public\SteamBridge_log.txt",
    os.path.join(build_dir, "bridge_ready.txt"),
    os.path.join(loader_root, "bridge_ready.txt")
]
for sf in stale_files:
    if os.path.exists(sf):
        try:
            os.remove(sf)
            print(f"  Removed stale file: {sf}")
        except Exception as e:
            print(f"  Could not remove {sf}: {e}")

print("3. Building payload.zip for installer...")
zip_path = r"C:\Users\clemc\Clemtout-Launcher-Portable.zip"
with zipfile.ZipFile(zip_path, 'w', zipfile.ZIP_DEFLATED) as z:
    z.write(os.path.join(launcher_root, "Clemtout-Launcher.exe"), "Clemtout-Launcher.exe")
    z.write(os.path.join(launcher_root, "icon.ico"), "icon.ico")
    for fname in files_to_sync:
        fpath = os.path.join(launcher_tools, fname)
        if os.path.exists(fpath):
            z.write(fpath, f"tools/photon/{fname}")
            print(f"  Added to zip: tools/photon/{fname}")

print(f"Payload zip size: {os.path.getsize(zip_path)} bytes")

# Installer.cs is already compiled and styled
print("4. Compiling Clemtout-Launcher-Setup.exe...")
csc_cmd = [
    r"C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe",
    "/target:winexe",
    rf"/out:{os.path.join(launcher_root, 'Clemtout-Launcher-Setup.exe')}",
    rf"/win32icon:{os.path.join(launcher_root, 'icon.ico')}",
    rf"/resource:{zip_path},payload.zip",
    "/reference:System.Windows.Forms.dll,System.Drawing.dll,System.IO.Compression.dll,System.IO.Compression.FileSystem.dll",
    r"C:\Users\clemc\Installer.cs"
]
res = subprocess.run(csc_cmd, capture_output=True, text=True)
print(res.stdout)
if res.returncode != 0:
    print("CSC ERROR:", res.stderr)
    exit(1)

setup_exe = os.path.join(launcher_root, "Clemtout-Launcher-Setup.exe")
print(f"Setup compiled successfully: {setup_exe} ({os.path.getsize(setup_exe)} bytes)")

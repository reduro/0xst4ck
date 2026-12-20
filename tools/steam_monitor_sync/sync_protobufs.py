#!/usr/bin/env python3
"""
Steam Protobuf Synchronizer & Bot.
Automatically pulls the latest Steam client and WebUI protobuf definitions
from SteamTracking/Protobufs and structures them into steamclient/ and steamui/ branches.
"""

import os
import sys
import shutil
import subprocess
import argparse
from pathlib import Path

UPSTREAM_REPO = "https://github.com/SteamTracking/Protobufs.git"

def run_cmd(cmd, cwd=None):
    res = subprocess.run(cmd, cwd=cwd, shell=True, capture_output=True, text=True)
    if res.returncode != 0:
        print(f"[ERROR] Command failed: {cmd}\n{res.stderr}", file=sys.stderr)
    return res

def sync_protobufs(target_dir: Path, temp_dir: Path):
    target_dir.mkdir(parents=True, exist_ok=True)
    steamclient_dir = target_dir / "steamclient"
    steamui_dir = target_dir / "steamui"
    steamclient_dir.mkdir(exist_ok=True)
    steamui_dir.mkdir(exist_ok=True)

    clone_dir = temp_dir / "Protobufs_upstream"
    if clone_dir.exists():
        shutil.rmtree(clone_dir, ignore_errors=True)

    print(f"[*] Cloning upstream {UPSTREAM_REPO} (depth=1)...")
    res = run_cmd(f"git clone --depth 1 {UPSTREAM_REPO} \"{clone_dir}\"")
    if res.returncode != 0:
        print("[!] Failed to clone upstream repo.", file=sys.stderr)
        return False

    upstream_steam = clone_dir / "steam"
    upstream_webui = clone_dir / "webui"

    copied_sc = 0
    copied_ui = 0

    if upstream_steam.exists():
        for f in upstream_steam.glob("**/*.proto"):
            rel = f.relative_to(upstream_steam)
            dest = steamclient_dir / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(f, dest)
            copied_sc += 1

    if upstream_webui.exists():
        for f in upstream_webui.glob("**/*.proto"):
            rel = f.relative_to(upstream_webui)
            dest = steamui_dir / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(f, dest)
            copied_ui += 1

    print(f"[+] Synchronized {copied_sc} steamclient protos and {copied_ui} steamui protos into {target_dir}")
    shutil.rmtree(clone_dir, ignore_errors=True)
    return True

def main():
    parser = argparse.ArgumentParser(description="Sync Steam Protobufs")
    parser.add_argument("--output", "-o", default=r"C:\Serveur\steam-monitor", help="Path to steam-monitor repo")
    args = parser.parse_args()

    out_path = Path(args.output)
    temp_dir = out_path / ".sync_temp"
    temp_dir.mkdir(parents=True, exist_ok=True)

    try:
        success = sync_protobufs(out_path, temp_dir)
        if success:
            print("[+] Sync complete.")
    finally:
        if temp_dir.exists():
            shutil.rmtree(temp_dir, ignore_errors=True)

if __name__ == "__main__":
    main()

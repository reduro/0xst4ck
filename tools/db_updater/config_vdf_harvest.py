"""
config_vdf_harvest.py — Standalone test: extract every depot key from a
local Steam install's `config.vdf`, cross-reference with every
`appmanifest_*.acf` to recover the parent appid for each depot, then diff
against our existing `depot_key.json`.

Reads  (default paths, overridable):
    C:\\Program Files (x86)\\Steam\\config\\config.vdf
    C:\\Program Files (x86)\\Steam\\steamapps\\appmanifest_*.acf
    C:\\Users\\clemc\\Downloads\\Data_SDK-main\\Data_SDK-main\\depot_key\\depot_key.json

Writes:
    would_contribute.json   (what the launcher would POST)
    orphan_depots.json      (depots with keys but no known parent appid)

Usage:
    python config_vdf_harvest.py
    python config_vdf_harvest.py --steam "D:\\SteamLibrary" --db "<path>\\depot_key.json"
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Optional


# ---------- Minimal VDF text parser ----------

def _strip_comments(text: str) -> str:
    out: list[str] = []
    for line in text.splitlines():
        idx = line.find("//")
        if idx != -1 and line[:idx].count('"') % 2 == 0:
            line = line[:idx]
        out.append(line)
    return "\n".join(out)


def parse_vdf(text: str) -> dict:
    text = _strip_comments(text)
    i = [0]
    n = len(text)

    def skip_ws() -> None:
        while i[0] < n and text[i[0]] in " \t\r\n":
            i[0] += 1

    def read_token() -> Optional[str]:
        skip_ws()
        if i[0] >= n:
            return None
        c = text[i[0]]
        if c == '"':
            i[0] += 1
            start = i[0]
            buf: list[str] = []
            while i[0] < n and text[i[0]] != '"':
                if text[i[0]] == "\\" and i[0] + 1 < n:
                    buf.append(text[i[0] + 1])
                    i[0] += 2
                else:
                    buf.append(text[i[0]])
                    i[0] += 1
            if i[0] < n:
                i[0] += 1
            return "".join(buf)
        if c in "{}":
            i[0] += 1
            return c
        start = i[0]
        while i[0] < n and text[i[0]] not in ' \t\r\n{}"':
            i[0] += 1
        return text[start:i[0]]

    def read_value_or_block():
        skip_ws()
        if i[0] >= n:
            return None
        if text[i[0]] == "{":
            i[0] += 1
            d: dict = {}
            while True:
                skip_ws()
                if i[0] >= n:
                    return d
                if text[i[0]] == "}":
                    i[0] += 1
                    return d
                key = read_token()
                if key is None or key == "}":
                    return d
                val = read_value_or_block()
                if val is None:
                    return d
                d[key] = val
            return d
        return read_token()

    result: dict = {}
    while True:
        key = read_token()
        if key is None:
            break
        val = read_value_or_block()
        if val is None:
            break
        result[key] = val
    return result


def walk(d, *path):
    cur = d
    for p in path:
        if not isinstance(cur, dict):
            return None
        # Case-insensitive lookup (Steam uses mixed case).
        found = None
        for k, v in cur.items():
            if k.lower() == p.lower():
                found = v
                break
        if found is None:
            return None
        cur = found
    return cur


# ---------- Harvesters ----------

def harvest_config_vdf(path: Path) -> dict[str, str]:
    """{depot_id: DecryptionKey (lowercase hex)}"""
    data = parse_vdf(path.read_text(encoding="utf-8", errors="replace"))
    depots = walk(data, "InstallConfigStore", "Software", "Valve", "Steam", "depots") or \
             walk(data, "Software", "Valve", "Steam", "depots")
    if not isinstance(depots, dict):
        return {}
    out: dict[str, str] = {}
    for depot_id, info in depots.items():
        if not isinstance(info, dict):
            continue
        key = None
        for k, v in info.items():
            if k.lower() == "decryptionkey" and isinstance(v, str):
                key = v
                break
        if key:
            out[str(depot_id)] = key.lower()
    return out


def harvest_appmanifests(steamapps: Path) -> dict[str, list[tuple[str, str]]]:
    """{appid: [(depot_id, manifest_gid), ...]}"""
    results: dict[str, list[tuple[str, str]]] = {}
    for acf in steamapps.glob("appmanifest_*.acf"):
        try:
            text = acf.read_text(encoding="utf-8", errors="replace")
            data = parse_vdf(text)
        except Exception as e:
            print(f"skip {acf.name}: {e}", file=sys.stderr)
            continue
        state = walk(data, "AppState")
        if not isinstance(state, dict):
            continue
        appid = None
        for k, v in state.items():
            if k.lower() == "appid" and isinstance(v, str):
                appid = v
                break
        if not appid:
            continue
        depots_block = None
        for k, v in state.items():
            if k.lower() == "installeddepots" and isinstance(v, dict):
                depots_block = v
                break
        if not isinstance(depots_block, dict):
            continue
        entries: list[tuple[str, str]] = []
        for did, info in depots_block.items():
            mid = ""
            if isinstance(info, dict):
                for k, v in info.items():
                    if k.lower() == "manifest" and isinstance(v, str):
                        mid = v
                        break
            entries.append((str(did), mid))
        results[str(appid)] = entries
    return results


# ---------- Diff ----------

def build_db_depot_index(db: dict) -> dict[str, tuple[str, dict]]:
    """depot_id -> (parent_appid, existing_depot_entry)"""
    idx: dict[str, tuple[str, dict]] = {}
    for appid, entry in db.items():
        if not isinstance(entry, dict):
            continue
        for d in entry.get("depots", []):
            did = str(d.get("depot_id") or "")
            if did and did not in idx:
                idx[did] = (str(appid), d)
    return idx


def diff(keys: dict[str, str],
         depot_to_app: dict[str, tuple[str, str]],
         db: dict) -> dict:
    db_depot_idx = build_db_depot_index(db)

    new_games: list[dict] = []
    new_depots: list[dict] = []
    fresh_keys: list[dict] = []
    already: list[str] = []
    orphan: list[str] = []
    recovered: int = 0

    for depot_id, key in keys.items():
        if depot_id in depot_to_app:
            appid, manifest_gid = depot_to_app[depot_id]
        elif depot_id in db_depot_idx:
            # Recovered via reverse index: we knew this depot belonged to
            # <appid> in the DB, even though it's not installed right now.
            appid, _existing = db_depot_idx[depot_id]
            manifest_gid = ""
            recovered += 1
        else:
            orphan.append(depot_id)
            continue
        entry = db.get(str(appid))
        payload = {
            "appid": appid,
            "depot_id": depot_id,
            "depot_key": key,
            "manifest_gid": manifest_gid,
        }
        if entry is None:
            new_games.append(payload)
            continue
        existing = next(
            (d for d in entry.get("depots", [])
             if str(d.get("depot_id")) == depot_id),
            None,
        )
        if existing is None:
            new_depots.append(payload)
            continue
        old_key = (existing.get("depot_key") or "").lower()
        if old_key != key:
            fresh_keys.append({**payload, "old_key": old_key})
        else:
            already.append(depot_id)

    return {
        "new_games": new_games,
        "new_depots": new_depots,
        "fresh_keys": fresh_keys,
        "already": already,
        "orphan": orphan,
        "recovered_via_db_index": recovered,
    }


# ---------- Main ----------

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--steam", default=r"C:\Program Files (x86)\Steam",
                    help="Steam install root")
    ap.add_argument("--db", default=r"C:\Users\clemc\Downloads\Data_SDK-main\Data_SDK-main\depot_key\depot_key.json",
                    help="existing depot_key.json")
    ap.add_argument("--out", default=None,
                    help="contribution payload output (default: would_contribute.json next to script)")
    ap.add_argument("--orphan-out", default=None,
                    help="orphan dump output (default: orphan_depots.json next to script)")
    args = ap.parse_args()

    steam = Path(args.steam)
    config_vdf = steam / "config" / "config.vdf"
    steamapps = steam / "steamapps"
    db_path = Path(args.db)

    for p, label in [(config_vdf, "config.vdf"), (steamapps, "steamapps"), (db_path, "depot_key.json")]:
        if not p.exists():
            print(f"missing {label}: {p}", file=sys.stderr); sys.exit(2)

    print(f"Steam root  : {steam}")
    print(f"config.vdf  : {config_vdf}")
    print(f"depot DB    : {db_path}")
    print()

    keys = harvest_config_vdf(config_vdf)
    print(f"depot keys in config.vdf       : {len(keys)}")
    app_depots = harvest_appmanifests(steamapps)
    print(f"installed apps (acf files)     : {len(app_depots)}")
    total_installed_depots = sum(len(v) for v in app_depots.values())
    print(f"installed depots in acf files  : {total_installed_depots}")

    depot_to_app: dict[str, tuple[str, str]] = {}
    for appid, entries in app_depots.items():
        for did, mid in entries:
            if did not in depot_to_app:
                depot_to_app[did] = (appid, mid)

    db = json.loads(db_path.read_text(encoding="utf-8"))
    print(f"depot_key.json top-level games : {len(db)}")
    print()

    result = diff(keys, depot_to_app, db)

    print("=== DIFF vs existing DB ===")
    print(f"already in DB with same key    : {len(result['already'])}")
    print(f"NEW games (appid not in DB)    : {len(result['new_games'])}")
    print(f"new depot in a known game      : {len(result['new_depots'])}")
    print(f"fresh key (differs from DB)    : {len(result['fresh_keys'])}")
    print(f"orphan (parent unknown)        : {len(result['orphan'])}")
    print(f"  (of which recovered via DB   : {result['recovered_via_db_index']})")
    print()

    if result["new_games"]:
        print("--- sample new_games (up to 5) ---")
        for x in result["new_games"][:5]:
            print(f"  appid {x['appid']:>10}  depot {x['depot_id']:>10}  key {x['depot_key'][:12]}...")
    if result["new_depots"]:
        print("\n--- sample new_depots (up to 5) ---")
        for x in result["new_depots"][:5]:
            print(f"  appid {x['appid']:>10}  depot {x['depot_id']:>10}  key {x['depot_key'][:12]}...")
    if result["fresh_keys"]:
        print("\n--- sample fresh_keys (up to 5) ---")
        for x in result["fresh_keys"][:5]:
            print(f"  appid {x['appid']:>10}  depot {x['depot_id']:>10}  "
                  f"new {x['depot_key'][:12]}...  old {x['old_key'][:12]}...")

    script_dir = Path(__file__).parent
    out_path = Path(args.out) if args.out else script_dir / "would_contribute.json"
    orphan_path = Path(args.orphan_out) if args.orphan_out else script_dir / "orphan_depots.json"
    contribution = {
        "new_games": result["new_games"],
        "new_depots": result["new_depots"],
        "fresh_keys": result["fresh_keys"],
    }
    out_path.write_text(json.dumps(contribution, indent=2, ensure_ascii=False), encoding="utf-8")
    orphan_path.write_text(
        json.dumps({"orphan_depot_ids": result["orphan"],
                    "keys": {d: keys[d] for d in result["orphan"]}},
                   indent=2, ensure_ascii=False),
        encoding="utf-8",
    )

    print(f"\n-> would_contribute : {out_path}")
    print(f"-> orphan_depots    : {orphan_path}")


if __name__ == "__main__":
    main()

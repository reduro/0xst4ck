"""
walftech_delta.py — Fill depot_key.json with every appid still missing by
scraping walftech.com.

Reads  : games_appid.json, depot_key.json
Writes : depot_key.json  (merged, same shape as existing entries)
State  : walftech_delta.state.json   (resume support)
Dead   : walftech_dead_appids.json   (404 / unparseable / no data)

Usage (inside this folder):
    python walftech_delta.py --db C:\\Users\\clemc\\Downloads\\Data_SDK-main\\Data_SDK-main

Optional flags:
    --concurrency N   number of parallel walftech requests  (default 20)
    --rate N          max requests per second overall       (default 20)
    --flush N         persist to disk every N finished apps (default 50)
    --limit N         stop after N new apps (debug)         (default 0 = all)
"""

from __future__ import annotations

import argparse
import asyncio
import hashlib
import io
import json
import os
import re
import signal
import sys
import time
import zipfile
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional

try:
    import aiohttp
except ImportError:
    sys.stderr.write(
        "aiohttp is required. Install with:\n    pip install aiohttp\n"
    )
    sys.exit(1)


UA = ("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
      "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36")

PROXY = "https://walftech.com/proxy.php?id={}"
GATE = "https://walftech.com/gate.php"
DEPOTBOX = "https://walftech.com/depotbox_lua.php?id={}&token={}&format=lua"
REFERER = "https://walftech.com/generator.html"
CATALOG = "https://walftech.com/gamelist/api/get_games.php?_t={}"

# 404 pages walftech serves when an appid isn't in their catalog.
NOT_AVAILABLE_SNIPPET = b"Archivo no disponible"

RE_ADDAPPID1 = re.compile(r"addappid\s*\(\s*(\d+)\s*\)", re.IGNORECASE)
RE_ADDAPPID3 = re.compile(
    r"addappid\s*\(\s*(\d+)\s*,\s*[01]\s*,\s*\"([0-9a-fA-F]+)\"\s*\)",
    re.IGNORECASE,
)
RE_MANIFEST = re.compile(
    r"setmanifestid\s*\(\s*(\d+)\s*,\s*\"(\d+)\"",
    re.IGNORECASE,
)
RE_CF = re.compile(rb"(cf-challenge|_cf_chl|<title>Just a moment)", re.IGNORECASE)

ZIP_MAGIC = b"PK\x03\x04"


def extract_lua_from_bytes(body: bytes) -> Optional[str]:
    """proxy.php and depotbox_lua.php can return either raw Lua text or a
    small ZIP archive containing one or more .lua files. Unify both into a
    single text blob the Lua regex parser can eat."""
    if not body:
        return None
    if body.startswith(ZIP_MAGIC):
        try:
            with zipfile.ZipFile(io.BytesIO(body)) as zf:
                parts: list[str] = []
                for name in zf.namelist():
                    if name.lower().endswith(".lua"):
                        try:
                            parts.append(zf.read(name).decode("utf-8", errors="replace"))
                        except Exception:
                            continue
                if parts:
                    return "\n".join(parts)
        except zipfile.BadZipFile:
            return None
        return None

    try:
        text = body.decode("utf-8", errors="replace")
    except Exception:
        return None
    if "addappid" in text.lower():
        return text
    return None


@dataclass
class Stats:
    started: float = field(default_factory=time.time)
    done: int = 0
    added: int = 0
    dead: int = 0
    cf_fallbacks: int = 0
    errors: int = 0

    def line(self, pending: int) -> str:
        elapsed = time.time() - self.started
        rate = self.done / elapsed if elapsed > 0 else 0.0
        eta = (pending / rate) if rate > 0 else float("inf")
        eta_str = f"{int(eta // 60)}m{int(eta % 60):02d}s" if eta != float("inf") else "?"
        return (
            f"done={self.done} added={self.added} dead={self.dead} "
            f"cf={self.cf_fallbacks} err={self.errors} "
            f"rate={rate:.1f}/s pending={pending} eta={eta_str}"
        )


# ---------- IO ----------

def load_json(p: Path, default):
    if not p.exists():
        return default
    with p.open("r", encoding="utf-8") as f:
        return json.load(f)


def atomic_write_json(p: Path, data):
    tmp = p.with_suffix(p.suffix + ".tmp")
    with tmp.open("w", encoding="utf-8") as f:
        json.dump(data, f, ensure_ascii=False, indent=2)
    tmp.replace(p)


# ---------- Lua parser ----------

def parse_lua(appid: str, lua: str) -> Optional[dict]:
    """Return {'appid', 'depots': [...], 'dlc_appids': [...]} or None if empty."""
    depots: dict[str, dict] = {}
    dlc_appids: list[str] = []
    saw_self = False

    for match in RE_ADDAPPID3.finditer(lua):
        depot_id, key = match.group(1), match.group(2).lower()
        depots.setdefault(depot_id, {"depot_id": depot_id})["depot_key"] = key

    for match in RE_MANIFEST.finditer(lua):
        depot_id, mid = match.group(1), match.group(2)
        depots.setdefault(depot_id, {"depot_id": depot_id})["current_manifest_gid"] = mid

    three_arg_ids = {m.group(1) for m in RE_ADDAPPID3.finditer(lua)}
    for match in RE_ADDAPPID1.finditer(lua):
        aid = match.group(1)
        if aid in three_arg_ids:
            continue
        if aid == appid:
            saw_self = True
        else:
            if aid not in dlc_appids:
                dlc_appids.append(aid)

    if not depots and not saw_self and not dlc_appids:
        return None

    entry = {
        "appid": appid,
        "depots": [
            {
                "depot_id": d["depot_id"],
                "current_manifest_gid": d.get("current_manifest_gid", ""),
                "depot_key": d.get("depot_key", ""),
            }
            for d in depots.values()
        ],
    }
    if dlc_appids:
        entry["dlc_appids"] = dlc_appids
    return entry


# ---------- walftech protocol ----------

def _solve_pow(challenge: str, difficulty: int, cap: int = 20_000_000) -> Optional[str]:
    target = "0" * difficulty
    for n in range(cap):
        h = hashlib.sha256(f"{challenge}:{n}".encode()).hexdigest()
        if h.startswith(target):
            return str(n)
    return None


async def _pow_token(session: aiohttp.ClientSession, appid: str) -> Optional[str]:
    headers = {
        "accept": "*/*",
        "content-type": "application/json",
        "origin": "https://walftech.com",
        "referer": REFERER,
    }
    try:
        async with session.post(GATE, headers=headers, json={"action": "challenge"}) as r:
            if r.status != 200:
                return None
            j = await r.json(content_type=None)
    except Exception:
        return None

    challenge = j.get("challenge")
    difficulty = int(j.get("difficulty", 4))
    if not challenge:
        return None
    nonce = _solve_pow(challenge, difficulty)
    if nonce is None:
        return None

    payload = {"action": "redeem", "id": appid,
               "challenge": challenge, "nonce": nonce}
    try:
        async with session.post(GATE, headers=headers, json=payload) as r:
            if r.status != 200:
                return None
            j = await r.json(content_type=None)
    except Exception:
        return None
    return j.get("token") or j.get("result")


async def fetch_lua(session: aiohttp.ClientSession, appid: str, stats: Stats) -> Optional[str]:
    try:
        async with session.get(PROXY.format(appid),
                               headers={"referer": REFERER},
                               timeout=aiohttp.ClientTimeout(total=30)) as r:
            status = r.status
            body = await r.read()
    except asyncio.TimeoutError:
        stats.errors += 1
        return None
    except Exception:
        stats.errors += 1
        return None

    # Walftech signals "I don't have this appid" with a 404 + Spanish HTML.
    if status == 404 or NOT_AVAILABLE_SNIPPET in body:
        return None

    # proxy.php may serve either a raw Lua text blob OR a small ZIP with the
    # .lua inside. Unify them. If parse fails it's probably Cloudflare → PoW.
    if body and not RE_CF.search(body) and b"<html" not in body[:200].lower():
        text = extract_lua_from_bytes(body)
        if text is not None:
            return text

    stats.cf_fallbacks += 1
    token = await _pow_token(session, appid)
    if not token:
        return None

    try:
        async with session.get(DEPOTBOX.format(appid, token),
                               headers={"referer": REFERER},
                               timeout=aiohttp.ClientTimeout(total=45)) as r:
            if r.status != 200:
                return None
            body = await r.read()
    except Exception:
        stats.errors += 1
        return None

    if not body or RE_CF.search(body) or NOT_AVAILABLE_SNIPPET in body:
        return None
    return extract_lua_from_bytes(body)


async def fetch_catalog(session: aiohttp.ClientSession) -> Optional[set[str]]:
    """Fetch walftech's own catalog so we only scrape appids they actually have."""
    import time as _t
    url = CATALOG.format(int(_t.time() * 1000))
    try:
        async with session.get(url, headers={"referer": REFERER},
                               timeout=aiohttp.ClientTimeout(total=30)) as r:
            if r.status != 200:
                return None
            data = await r.json(content_type=None)
    except Exception as e:
        print(f"catalog fetch failed: {e}", file=sys.stderr)
        return None
    ids = {str(entry["id"]) for entry in data if isinstance(entry, dict) and "id" in entry}
    return ids


# ---------- Rate limiter ----------

class TokenBucket:
    def __init__(self, rate: float):
        self.rate = rate
        self.tokens = rate
        self.updated = time.monotonic()
        self.lock = asyncio.Lock()

    async def take(self):
        async with self.lock:
            while True:
                now = time.monotonic()
                self.tokens = min(self.rate, self.tokens + (now - self.updated) * self.rate)
                self.updated = now
                if self.tokens >= 1:
                    self.tokens -= 1
                    return
                wait = (1 - self.tokens) / self.rate
                await asyncio.sleep(wait)


# ---------- Main loop ----------

async def worker(name: str, queue: asyncio.Queue, bucket: TokenBucket,
                 session: aiohttp.ClientSession, depot_db: dict,
                 dead: set[str], stats: Stats, state_file: Path,
                 lock: asyncio.Lock, flush_every: int, target_db: Path,
                 dead_file: Path):
    while True:
        try:
            appid: str = await queue.get()
        except asyncio.CancelledError:
            return
        if appid is None:
            queue.task_done()
            return

        await bucket.take()
        lua = await fetch_lua(session, appid, stats)
        entry = parse_lua(appid, lua) if lua else None

        async with lock:
            if entry is not None and (entry["depots"] or entry.get("dlc_appids")):
                depot_db[appid] = entry
                stats.added += 1
            else:
                dead.add(appid)
                stats.dead += 1
            stats.done += 1

            if stats.done % flush_every == 0:
                atomic_write_json(target_db, depot_db)
                atomic_write_json(dead_file, sorted(dead))
                atomic_write_json(state_file, {"last_flush": stats.done})
                pending = queue.qsize()
                print(f"[{time.strftime('%H:%M:%S')}] {stats.line(pending)}", flush=True)

        queue.task_done()


async def run(args):
    db_dir = Path(args.db)
    games_path = db_dir / "games_appid.json"
    depot_path = Path(args.depot_key) if args.depot_key else (db_dir / "depot_key" / "depot_key.json")
    dead_path = Path(args.dead) if args.dead else (db_dir / "walftech_dead_appids.json")
    state_path = Path(args.state) if args.state else (db_dir / "walftech_delta.state.json")

    if not games_path.exists():
        print(f"missing: {games_path}", file=sys.stderr); sys.exit(2)
    if not depot_path.exists():
        print(f"missing: {depot_path}", file=sys.stderr); sys.exit(2)

    print(f"games_appid : {games_path}")
    print(f"depot_key   : {depot_path}")
    print(f"dead list   : {dead_path}")
    print(f"state       : {state_path}")

    games = load_json(games_path, [])
    depot_db = load_json(depot_path, {})
    dead = set(str(x) for x in load_json(dead_path, []))

    covered = set(depot_db.keys())
    all_ids = [str(g["appid"]) for g in games if isinstance(g, dict) and "appid" in g]

    connector = aiohttp.TCPConnector(limit=args.concurrency * 2, ttl_dns_cache=300)
    timeout = aiohttp.ClientTimeout(total=60)
    async with aiohttp.ClientSession(connector=connector, timeout=timeout,
                                     headers={"User-Agent": UA}) as session:
        catalog: Optional[set[str]] = None
        if not args.no_catalog:
            print("fetching walftech catalog...", end=" ", flush=True)
            catalog = await fetch_catalog(session)
            if catalog is None:
                print("FAILED (will fall back to full scan)")
            else:
                print(f"{len(catalog)} entries")

        all_set = set(all_ids)
        if catalog is not None:
            # Only scrape appids walftech is known to have AND Steam still lists.
            candidate_pool = (catalog & all_set) - covered - dead
        else:
            candidate_pool = (all_set - covered) - dead

        missing = [a for a in all_ids if a in candidate_pool]
        if args.limit > 0:
            missing = missing[: args.limit]

        print(f"Steam games        : {len(all_ids)}")
        print(f"already in DB      : {len(covered)}")
        print(f"dead listed        : {len(dead)}")
        if catalog is not None:
            print(f"walftech catalog   : {len(catalog)}")
            print(f"catalog & Steam    : {len(catalog & all_set)}")
        print(f"to fetch           : {len(missing)}")
        if not missing:
            print("nothing to do."); return

        bucket = TokenBucket(args.rate)
        queue: asyncio.Queue = asyncio.Queue()
        for aid in missing:
            queue.put_nowait(aid)

        stats = Stats()
        lock = asyncio.Lock()
        workers = [
            asyncio.create_task(worker(
                f"w{i}", queue, bucket, session, depot_db, dead, stats,
                state_path, lock, args.flush, depot_path, dead_path,
            ))
            for i in range(args.concurrency)
        ]

        def _stop(*_):
            print("\nstopping... flushing current state.", flush=True)
            for w in workers:
                w.cancel()
        if os.name != "nt":
            for sig in (signal.SIGINT, signal.SIGTERM):
                signal.signal(sig, _stop)

        try:
            await queue.join()
        except (KeyboardInterrupt, asyncio.CancelledError):
            pass
        finally:
            for _ in workers:
                queue.put_nowait(None)
            await asyncio.gather(*workers, return_exceptions=True)
            async with lock:
                atomic_write_json(depot_path, depot_db)
                atomic_write_json(dead_path, sorted(dead))
                atomic_write_json(state_path, {"last_flush": stats.done, "finished": True})
            print(f"\nFINAL: {stats.line(queue.qsize())}")


def parse_args():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--db", default=r"C:\Users\clemc\Downloads\Data_SDK-main\Data_SDK-main",
                   help="Data_SDK-main root (contains games_appid.json and depot_key/)")
    p.add_argument("--depot-key", default=None, help="override depot_key.json path")
    p.add_argument("--dead", default=None, help="override dead-list path")
    p.add_argument("--state", default=None, help="override state file path")
    p.add_argument("--concurrency", type=int, default=20)
    p.add_argument("--rate", type=float, default=20.0, help="requests per second cap")
    p.add_argument("--flush", type=int, default=50, help="persist every N done")
    p.add_argument("--limit", type=int, default=0, help="debug: stop after N apps")
    p.add_argument("--no-catalog", action="store_true",
                   help="skip walftech catalog fetch; scan the full Steam games list")
    return p.parse_args()


def main():
    args = parse_args()
    try:
        asyncio.run(run(args))
    except KeyboardInterrupt:
        print("interrupted.")


if __name__ == "__main__":
    main()

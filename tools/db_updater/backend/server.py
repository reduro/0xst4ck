"""
clemtout-db — Crowdsourced Steam depot-key aggregator.

Launchers POST the depot keys they find in their users' local Steam
`config.vdf` (after reverse-indexing the parent appid from installed
`appmanifest_*.acf` files or the embedded DB). The server validates,
dedupes, and serves the merged master as a single gzip JSON.

Endpoints:
    POST /contribute       body: {client_version, entries:[...]}  -> counts
    GET  /stats                                                    -> counts
    GET  /depot_key.json.gz                                        -> master
"""

from __future__ import annotations

import gzip
import json
import sqlite3
import time
from pathlib import Path
from typing import Optional

from fastapi import FastAPI, HTTPException, Request
from fastapi.responses import Response
from pydantic import BaseModel, Field


APP_ROOT = Path(__file__).parent
DB_PATH = APP_ROOT / "contributions.sqlite"

# Steamworks runtimes / VR / Linux runtime — depot keys of no value to us.
APPID_BLACKLIST = {"228980", "1070560", "1391110", "1628350", "250820"}

# Simple in-memory rate limit: per-IP tokens, refills over time.
_rate: dict[str, tuple[float, float]] = {}
RATE_PER_MIN = 60  # 60 requests per minute per IP overall
BURST = 20


def db() -> sqlite3.Connection:
    conn = sqlite3.connect(DB_PATH)
    conn.execute("PRAGMA journal_mode = WAL")
    conn.execute("PRAGMA synchronous = NORMAL")
    conn.execute(
        """CREATE TABLE IF NOT EXISTS depot_keys (
            depot_id      TEXT PRIMARY KEY,
            appid         TEXT NOT NULL,
            depot_key     TEXT NOT NULL,
            manifest_gid  TEXT NOT NULL DEFAULT '',
            source_ip     TEXT,
            first_seen    INTEGER,
            last_seen     INTEGER,
            contributions INTEGER DEFAULT 1
        )"""
    )
    conn.execute(
        "CREATE INDEX IF NOT EXISTS idx_depot_keys_appid ON depot_keys(appid)"
    )
    return conn


def rate_ok(ip: str) -> bool:
    now = time.monotonic()
    tokens, updated = _rate.get(ip, (float(BURST), now))
    tokens = min(BURST, tokens + (now - updated) * (RATE_PER_MIN / 60.0))
    if tokens < 1:
        _rate[ip] = (tokens, now)
        return False
    _rate[ip] = (tokens - 1, now)
    return True


class Entry(BaseModel):
    appid: str
    depot_id: str
    depot_key: str
    manifest_gid: Optional[str] = ""


class Batch(BaseModel):
    client_version: str = "unknown"
    entries: list[Entry] = Field(default_factory=list)


def valid_entry(e: Entry) -> bool:
    if not e.appid.isdigit() or not e.depot_id.isdigit():
        return False
    if e.appid in APPID_BLACKLIST:
        return False
    k = (e.depot_key or "").lower().strip()
    if len(k) != 64:
        return False
    if any(c not in "0123456789abcdef" for c in k):
        return False
    return True


app = FastAPI(title="clemtout-db", version="0.1.0")

_master_cache: dict = {"bytes": None, "built_at": 0.0, "rows": 0}
MASTER_TTL_S = 60


@app.post("/contribute")
async def contribute(batch: Batch, request: Request):
    ip = request.client.host if request.client else "unknown"
    if not rate_ok(ip):
        raise HTTPException(status_code=429, detail="rate limit")
    if len(batch.entries) > 2000:
        raise HTTPException(status_code=413, detail="batch too large (max 2000)")

    now = int(time.time())
    accepted = updated = rejected = 0
    conn = db()
    cur = conn.cursor()
    for e in batch.entries:
        if not valid_entry(e):
            rejected += 1
            continue
        key = e.depot_key.lower().strip()
        mid = (e.manifest_gid or "").strip()
        row = cur.execute(
            "SELECT depot_key, contributions FROM depot_keys WHERE depot_id = ?",
            (e.depot_id,),
        ).fetchone()
        if row is None:
            cur.execute(
                """INSERT INTO depot_keys
                   (depot_id, appid, depot_key, manifest_gid,
                    source_ip, first_seen, last_seen, contributions)
                   VALUES (?,?,?,?,?,?,?,1)""",
                (e.depot_id, e.appid, key, mid, ip, now, now),
            )
            accepted += 1
        elif row[0] != key:
            # Fresh key wins — Valve likely re-keyed this depot.
            cur.execute(
                """UPDATE depot_keys
                   SET appid=?, depot_key=?, manifest_gid=?,
                       last_seen=?, contributions=contributions+1
                   WHERE depot_id=?""",
                (e.appid, key, mid, now, e.depot_id),
            )
            updated += 1
        else:
            cur.execute(
                """UPDATE depot_keys
                   SET last_seen=?, contributions=contributions+1,
                       manifest_gid=COALESCE(NULLIF(?, ''), manifest_gid)
                   WHERE depot_id=?""",
                (now, mid, e.depot_id),
            )
    conn.commit()
    conn.close()
    # Invalidate the gzipped master cache.
    _master_cache["bytes"] = None
    return {"accepted": accepted, "updated": updated, "rejected": rejected,
            "client_version": batch.client_version}


@app.get("/stats")
async def stats():
    conn = db()
    cur = conn.cursor()
    row = cur.execute(
        "SELECT COUNT(*), COUNT(DISTINCT appid), MAX(last_seen), MIN(first_seen) "
        "FROM depot_keys"
    ).fetchone()
    conn.close()
    total, apps, last_update, first_seen = row or (0, 0, None, None)
    return {
        "total_depots": total or 0,
        "distinct_apps": apps or 0,
        "last_update": last_update,
        "first_seen": first_seen,
    }


def _build_master() -> bytes:
    conn = db()
    cur = conn.cursor()
    out: dict[str, dict] = {}
    for appid, depot_id, depot_key, manifest_gid in cur.execute(
        "SELECT appid, depot_id, depot_key, manifest_gid FROM depot_keys "
        "ORDER BY CAST(appid AS INTEGER), CAST(depot_id AS INTEGER)"
    ):
        entry = out.setdefault(appid, {"appid": appid, "depots": []})
        entry["depots"].append({
            "depot_id": depot_id,
            "current_manifest_gid": manifest_gid,
            "depot_key": depot_key,
        })
    rows = sum(len(e["depots"]) for e in out.values())
    conn.close()
    blob = json.dumps(out, ensure_ascii=False, separators=(",", ":")).encode()
    gz = gzip.compress(blob, compresslevel=9)
    _master_cache["bytes"] = gz
    _master_cache["built_at"] = time.monotonic()
    _master_cache["rows"] = rows
    return gz


@app.get("/depot_key.json.gz")
async def download():
    gz = _master_cache["bytes"]
    age = time.monotonic() - _master_cache["built_at"]
    if gz is None or age > MASTER_TTL_S:
        gz = _build_master()
    return Response(
        content=gz,
        media_type="application/gzip",
        headers={
            "Content-Disposition": 'attachment; filename="depot_key.json.gz"',
            "X-Row-Count": str(_master_cache["rows"]),
        },
    )


@app.get("/")
async def root():
    return {"service": "clemtout-db", "version": "0.1.0",
            "endpoints": ["/contribute (POST)", "/stats", "/depot_key.json.gz"]}

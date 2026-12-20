# clemtout-db backend

FastAPI service running on the Oracle VPS.

## Endpoints

| Method | URL                                              | Role                    |
|--------|--------------------------------------------------|-------------------------|
| POST   | `http://140.238.217.74/clemtout-db/contribute`   | Accept depot keys       |
| GET    | `http://140.238.217.74/clemtout-db/stats`        | Counters                |
| GET    | `http://140.238.217.74/clemtout-db/depot_key.json.gz` | Merged master DB   |

## Contribution payload

```json
POST /clemtout-db/contribute
{
    "client_version": "launcher-2.1.1",
    "entries": [
        {
            "appid": "714010",
            "depot_id": "714011",
            "depot_key": "f14e04a0...",          // 64 lowercase hex
            "manifest_gid": "1234567890123456789" // optional
        }
    ]
}
```

Response:

```json
{"accepted": N, "updated": N, "rejected": N, "client_version": "..."}
```

## Validation (server-side)

- `appid` and `depot_id` → digits only
- `depot_key` → exactly 64 lowercase hex characters
- `appid` in APPID_BLACKLIST (228980 / 1070560 / 1391110 / 1628350 / 250820) → rejected
- Rate limit: 60 req/min per IP, 20-burst, in-process token bucket
- Max 2000 entries per batch

## Fresh-key policy

If a `depot_id` already has a key AND the submitted key differs → **the new
key wins** and `updated` counter is incremented. This handles Valve rekeying
depots (observed, e.g. appid 2250500 Rhythia). The `source_ip` of the last
update is kept for audit.

## VPS deployment layout

```
/opt/clemtout-db/
├── server.py
├── venv/
├── contributions.sqlite        (WAL journal, auto-created)
└── ... (no other state)
```

systemd unit at `/etc/systemd/system/clemtout-db.service` — runs as
`ubuntu` user, binds `127.0.0.1:8789`, nginx reverse-proxies on raw-IP
`server_name 140.238.217.74`. `riftora.net` (named vhost) is untouched.

## Admin

```bash
# Logs
sudo journalctl -u clemtout-db -f

# Restart
sudo systemctl restart clemtout-db

# Clear the DB
/opt/clemtout-db/venv/bin/python3 -c "import sqlite3; \
  c=sqlite3.connect('/opt/clemtout-db/contributions.sqlite'); \
  c.execute('DELETE FROM depot_keys'); c.commit()"

# Redeploy server.py
scp -i <key> server.py ubuntu@140.238.217.74:/opt/clemtout-db/server.py
ssh -i <key> ubuntu@140.238.217.74 "sudo systemctl restart clemtout-db"
```

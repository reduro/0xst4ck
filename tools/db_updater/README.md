# db_updater

Keeps `depot_key.json` fresh by scraping walftech for every appid that is in
`games_appid.json` but not yet in `depot_key.json`.

## Install

```
pip install aiohttp
```

## Run

From this folder:

```
python walftech_delta.py
```

Default DB path points to `C:\Users\clemc\Downloads\Data_SDK-main\Data_SDK-main`.
Override with `--db <path>`.

### Flags

| Flag            | Default | Meaning                                       |
|-----------------|---------|-----------------------------------------------|
| `--db`          | see above | Data_SDK-main root folder                   |
| `--concurrency` | 20      | parallel walftech requests                    |
| `--rate`        | 20/s    | global request cap (across all workers)       |
| `--flush`       | 50      | write to disk every N finished apps           |
| `--limit`       | 0       | debug: stop after N apps (0 = everything)     |

## Resume

Writes to disk every `--flush` apps and on exit. Ctrl+C is safe — the current
state is flushed before quitting. Rerun with the same flags; already-seen apps
(both successful and dead) are skipped.

## Files touched

- `depot_key/depot_key.json` — merged in place (atomic write via `.tmp`)
- `walftech_dead_appids.json` — appids that returned nothing / 404 / unparseable
- `walftech_delta.state.json` — progress marker

## Debug a small batch first

```
python walftech_delta.py --limit 100 --concurrency 5 --rate 5
```

# Brave News sync

Syncs the channels, publishers and RSS feeds a user follows in Brave News
between their devices, using Brave Sync. It has its own "Brave News" toggle in
the sync settings and is behind the `BraveSyncBraveNews` feature (disabled by
default). The feature has no `brave://flags` entry: it is enabled through
Griffin, or locally with `--enable-features=BraveSyncBraveNews`.

## What is synced

One sync entity per subscription, using the `BRAVE_NEWS` data type
(`BraveNewsSpecifics`, field 10000002 in `EntitySpecifics`). Each
entity is a channel (locale + channel name), a publisher (publisher id) or a
direct feed (random id).

Like every Brave type, entities are encrypted with the sync chain's keys. The
server needs to know the specifics field to store them (brave/go-sync).

## Where things live

| Piece                      | Location                                                                 |
| -------------------------- | ------------------------------------------------------------------------ |
| Proto                      | `brave/components/sync/protocol/brave_news_specifics.proto`              |
| Data type, toggle and pref | `rewrite/components/sync/**` and `chromium_src/components/sync/**`       |
| Settings toggle            | `sync_controls` overrides (desktop), `BraveManageSyncSettings` (Android) |

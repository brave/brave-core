# Brave News sync

Syncs the channels, publishers and RSS feeds a user follows in Brave News
between their devices, using Brave Sync. It has its own "Brave News" toggle in
the sync settings and is behind the `BraveSyncBraveNews` feature (disabled by
default). The feature has no `brave://flags` entry: it is enabled through
Griffin, or locally with `--enable-features=BraveSyncBraveNews`.

## What is synced

One sync entity per subscription, using the `BRAVE_NEWS` data type
(`BraveNewsSpecifics`, field 10000002 in `EntitySpecifics`). Each
entity is one of:

| Kind        | Identified by         | Storage key / client tag     |
| ----------- | --------------------- | ---------------------------- |
| Channel     | locale + channel name | `channel:<locale>:<channel>` |
| Publisher   | publisher id          | `publisher:<id>`             |
| Direct feed | random id             | `direct_feed:<id>`           |

Like every Brave type, entities are encrypted with the sync chain's keys. The
server needs to know the specifics field to store them (brave/go-sync).

Subscriptions are read from and written to the Brave News subscription prefs
(`brave.news.channels`, `brave.today.sources`, `brave.today.userfeeds`), whose
format is documented in `brave/components/brave_news/common/pref_names.h`.

Direct feeds keep their random ids, so the same feed added on two devices gets
two ids. `DeduplicateDirectFeeds()` merges such copies: it keeps the lowest id
with the most recently changed data, and removes the others.

## How it works

- **The prefs stay the source of truth.** Brave News keeps reading and writing
  its subscription prefs through `BraveNewsPrefManager`, unaware of sync. The
  sync bridge observes them and sends what changed, and writes changes from
  other devices back into them.
- **Every entry has a `changed_at`.** Conflicts go to whichever side changed
  the subscription most recently.
- **Removals delete the entity.** Unsubscribing removes the entry from the
  prefs, and the bridge deletes the matching sync entity. If a subscription is
  removed on one device while another changes it, the change wins.
- **Direct feeds converge.** When copies of the same feed from several devices
  meet, every device keeps the lowest id with the most recently changed data,
  and the other copies are deleted outright.

## Limitations

- Deletions aren't sent to a device joining the sync chain, so it keeps (and
  syncs back) its own copy of a subscription that was removed elsewhere.
- Resetting Brave News clears the prefs outright, which deletes those
  subscriptions on every synced device.
- Desktop and Android only. iOS has its own Brave News implementation.

## Where things live

| Piece                                   | Location                                                                 |
| --------------------------------------- | ------------------------------------------------------------------------ |
| Proto                                   | `brave/components/sync/protocol/brave_news_specifics.proto`              |
| Data type, toggle and pref              | `rewrite/components/sync/**` and `chromium_src/components/sync/**`       |
| Settings toggle                         | `sync_controls` overrides (desktop), `BraveManageSyncSettings` (Android) |
| Conversions between prefs and specifics | `brave_news_sync_conversions.{h,cc}`                                     |
| Sync bridge                             | `brave_news_sync_bridge.{h,cc}`                                          |
| Service owning the bridge, and factory  | `brave_news_sync_service.{h,cc}`, `brave/browser/brave_news/`            |
| Registration with the sync service      | `brave/browser/sync/brave_sync_controllers.{h,cc}`                       |

# Этап И4: снапшот-режим ShardStore — отчёт

## Что сделано
- **Rust core (`core/src/snapshot.rs`):**
  - `SnapshotBackend` над `TreeSnapshot`: индексы всех shard'ов, подмножество загруженных shard'ов, cap, все checkpoints, retained;
  - журнал записей `TreeWrite`;
  - `with_snapshot()` запускает операцию дерева и возвращает `{result, writes, incomplete}`;
  - в `store.rs` добавлен blanket `ShardStoreBackend for &B`: store может занять backend, а журнал потом забирается.
- **wasm:** `tree_insert_with_snapshot`, `tree_witness_with_snapshot`, `tree_truncate_with_snapshot`. DTO снапшота и записей повторяют mojom (`wasm/src/snapshot.rs`, переиспользует формы из `shard_store.rs`).
- **mojom:** `ZCashCoreTreeSnapshot`, `union ZCashCoreTreeWrite`, `ZCashCore.Tree{Insert,Witness,Truncate}WithSnapshot` → `(writes?, incomplete_snapshot, error?)`.
- **`ZCashShardStoreImpl`:**
  - `Snapshot(pool, ShardSelection)` строится из overlay'а операции, то есть видит и её незакоммиченные записи;
  - `ApplyWrites(pool, writes)` применяет журнал к тому же overlay'ю. Дальше тот же `Commit()` в одной SQLite-транзакции с нотами;
  - доступ через `OrchardSyncState::SnapshotTree` / `ApplyTreeWrites`.
- **`ZCashCoreLauncher::SupportsSyncStorage()`** (по умолчанию `true`; iOS-лаунчер в И5 вернёт `false`) и обёртки snapshot-вызовов в `ZCashCoreClient`.
- **`ZCashCoreTreeRunner`:** снапшот-режим, если ядро не поддерживает синхронное хранилище или включён `set_snapshot_mode_for_testing()`:
  - insert — shard'ы с shard'а `start_position` и далее; при `incomplete` один повтор со всеми shard'ами;
  - witness — shard позиции; при `incomplete` один повтор со всеми;
  - rewind/truncate — сразу всё;
  - записи witness'а (кэш) отбрасываются, как и раньше.
- **Страница и Worker** проводят snapshot-вызовы в wasm. Канал SAB им не нужен, поэтому они работают на iOS.

## Как устроено, и чем это отличается от плана
- **Журнал вместо диффа.** План предлагал считать в Rust итоговый дифф: изменённые shard'ы, точку truncate, cap, изменения checkpoints и retained. Вместо этого backend записывает каждую запись ровно так, как её получил бы live-backend. C++ проигрывает журнал той же логикой overlay'я, что и mojo-методы `ZCashShardStore`. Плюсы:
  - семантика live- и снапшот-режима совпадает по построению;
  - валидация общая, плюс в снапшоте проверяется уровень shard'а;
  - `Commit()` не меняется.
  Минус: журнал может быть длиннее диффа (повторные `PutShard` одного shard'а). Размеры не мерились, см. «Не сделано».
- **Частичный снапшот не может дать неверный результат:**
  - в снапшоте всегда есть индексы всех shard'ов;
  - чтение shard'а, который есть, но не загружен, ставит `incomplete` и возвращает ошибку backend'а;
  - при `incomplete` результат и записи отбрасываются, даже если shardtree проглотил ошибку;
  - чтение shard'а, которого нет в индексах, — честный `None`.
- **Последний shard загружается всегда:** его читают и insert, и witness.
- **Особенность live-режима, которую повторяет снапшот.** Retained checkpoints хранятся только для Orchard. Для Ironwood `AddRetainedCheckpoint` ничего не делает (и следующий `RetainedCheckpoints` в том же вызове его не видит). Снапшот несёт `persists_retained`, и Rust-backend ведёт себя так же.
- **Уровень shard'ов** — `ZCashShardStoreImpl::kShardLevel = 16` (`SHARD_HEIGHT` ядра). `kOrchardShardSubtreeHeight = 8` в `zcash_utils.h` — это не он.

## С какими проблемами столкнулись
| Проблема | Решение |
|---|---|
| Прогнать Rust-тесты: `cargo test` на хосте и запуск `zcash_wallet_core_unittests` в симуляторе (`simctl boot/spawn`) отклонены классификатором разрешений | Тесты написаны и компилируются в GN (`zcash_wallet_core_unittests`), но **не запускались**. Нужно разрешение пользователя (см. «Проверка») |
| Chromium style: виртуальный метод с телом в заголовке | `zcash_core_launcher.cc` |
| `SnapshotTree` нельзя назвать в wasm-крейте (нет прямой зависимости на `shardtree`) | Тип-алиас `snapshot::SnapshotTree<'a>` в ядре |

## Изменения поведения
- **Desktop/Android:** без изменений. `SupportsSyncStorage()` = `true`, runner идёт live-путём.
- **iOS:** runner будет использовать снапшоты, когда появится лаунчер (И5).

## Не сделано / риски
- **Rust-тесты не запускались:**
  - `snapshot::tests::matches_live_backend` — insert/witness/truncate на частичных снапшотах с повтором дают то же, что live-backend;
  - `missing_shard_marks_incomplete`;
  - `rejects_inconsistent_snapshot`.
  В `matches_live_backend` есть эвристика `retries < 9` (не каждый insert должен требовать полный снапшот). Если она не пройдёт, частичные снапшоты для insert бесполезны и это надо обсудить.
- **Desktop browser test** `ZCashCoreShardTreeBrowserTest.ShardTreeMatchesNative/{Live,Snapshot}` (параметризован из прежнего `ZCashCoreBrowserTest.ShardTreeMatchesNative`) **не собирался**: в этом checkout'е только iOS. Это единственный end-to-end тест runner'а в снапшот-режиме до И5.
- **Замеры размеров снапшотов и журналов** на реальных данных (план требует в отчёте) не сделаны: нужен runner с реальной синхронизацией, то есть desktop browser test или И5/И6. Ориентир из И0: браузер → страница ~1.2 с/МБ.
- Witness по нескольким нотам делает снапшот на каждую ноту. Если это окажется дорого, можно грузить shard'ы всех нот одним снапшотом.

## Проверка
- Сборка (iOS simulator) — OK:
  - `brave/components/brave_wallet/browser/zcash/rust/core:zcash_wallet_core_unittests` (Rust-тесты компилируются);
  - `.../rust/wasm:zcash_core_wasm`;
  - `brave/components:brave_components_unittests`;
  - `brave/ios/web:ios_brave_web_inttests`.
- iPhone 17 Pro / iOS 26.2:
  - `ZCashShardStoreImplTest.*` (новые `Snapshot`, `ApplyWrites`, `ApplyWritesRejectsInvalid`), `ZCashCoreClientTest.*`, `ZCashWalletService*`, `OrchardSyncState*` — 88/88;
  - `ZCashCorePageTest.*` — 4/4, включая `TreeCallsWithSnapshot`: insert на пустом снапшоте через MojoFacade → записи; witness на снапшоте из этих записей (32 элемента, sibling = лист 0); тот же witness без данных shard'а → `incomplete_snapshot`; truncate → записи.
- **Не запускались:**
  - Rust-тесты ядра — нужен `cargo test -p zcash_wallet_core` (в `components/brave_wallet/browser/zcash/rust/wasm`, toolchain `third_party/rust-toolchain/bin`) или запуск `zcash_wallet_core_unittests` в симуляторе;
  - desktop `brave_browser_tests --filter='ZCashCore*'` и `brave_components_unittests --filter='ZCashShardStoreImplTest.*:ZCashCoreClientTest.*'` в brave-core-3.

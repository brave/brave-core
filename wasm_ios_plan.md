# ZCash wasm core на iOS — подробный план

## Контекст
На desktop Rust-слой Zcash уже работает в wasm в скрытой странице `chrome-untrusted://zcash-core/` (этапы 1–6, `wasm_gigaplan.md`, `wasm_phase*_report.md`). Сейчас там:
- деривация Orchard-ключей;
- расшифровка блоков;
- shard tree;
- пруфинг и финализация транзакций.

Браузер общается со страницей через `zcash_core.mojom`. Включение — флаг `kBraveWalletZCashWasmCoreFeature`.

На iOS путь не включается: `BraveWalletServiceDelegateIos` не переопределяет `CreateZCashCoreLauncher()`, поэтому работает нативный cxx-Rust в процессе браузера. Shielded и Ironwood на iOS включены по умолчанию.

Цель — тот же wasm core на iOS. Код страницы WKWebView выполняется в отдельном WebContent-процессе, так что изоляция «сетевые данные и секреты вне процесса браузера» сохраняется. В итоге можно будет удалить нативный orchard и halo2 и из iOS-бинаря (этап 8 общего плана).

План сохраняется в репозиторий как `wasm_ios_plan.md`. По каждому этапу пишется отчёт `wasm_ios_phase<N>_report.md` на русском, как раньше.

## Решения пользователя
- **Секреты** на iOS идут байтами: в mojom вводится union `ZCashCoreSecret { region | bytes }`. Desktop и Android остаются на shared memory с проверкой затирания; на iOS проверка слабее, это фиксируется в security review.
- **ShardStore.** Если спайк покажет, что `SharedArrayBuffer` + `Atomics.wait` в WKWebView недоступны, на iOS — режим «снапшот на вход, дельта на выход». Desktop и Android остаются на синхронном SAB-канале.
- **Скрытый `web::WebState`** живёт в обычном `ProfileIOS`, а не в OTR: у iOS только один OTR-профиль, и это инкогнито пользователя.

## Что уже известно (исследование кода)
| Факт | Где | Следствие |
|---|---|---|
| MojoFacade поддерживает только message pipes: `bindInterface`, `createMessagePipe`, `writeMessage`, `watch`. Все входящие handle'ы считаются pipe'ами | `ios/web/webui/mojo_facade.mm:193-224, 316-324, 354-358`; JS — `ui/webui/resources/js/ios/mojo_api.ts` | `UnsafeSharedMemoryRegion` и `mapBuffer` на iOS не работают → union для секретов |
| Страница может создать pipe и отдать конец в браузер (`bindNewPipeAndPassRemote`) | `mojo_api.ts:513-531`; прецедент — `ai_chat_untrusted_conversation_ui.mm:193-196` (`BindUntrustedUI(pending_remote)`) | `ZCashCoreHost.BindCore(remote, receiver)` переносится как есть |
| Mojo доступен только на main thread фрейма, только асинхронно. Байты в одну сторону кодируются base64, в другую — JSON-массивом чисел | `mojo_api.ts:560-570`; `mojo_facade.mm:118-122, 361-365` | Большие сообщения дорогие; Worker ходит в mojo через страницу (как на desktop). Размеры нужно мерить |
| `chrome-untrusted://` на iOS зарегистрирована; untrusted-хосты маппятся строкой в фабрике | `brave/ios/browser/web/brave_web_client.mm:113-123`; `brave/ios/browser/ui/webui/brave_web_ui_controller_factory.mm:116-137` | Новая ветка `kUntrustedZCashCoreHost` |
| `AddUntrustedInterface` и allowlist по origin для `bindInterface` | `brave/chromium_src/ios/web/web_state/web_state.mm`; прецедент — `ai_chat_untrusted_conversation_ui.mm:306-335` | Так регистрируется `ZCashCoreHost` |
| **CSP на iOS сейчас не отправляется**: upstream TODO выставляет `set_add_content_security_policy(false)` | `ios/web/webui/url_data_manager_ios_backend.mm:585-586` | Страница с секретами останется без CSP → нужно включить CSP opt-in для наших источников |
| API для COOP/COEP в `URLDataSourceIOS` нет; заголовки проходят в WebKit через Brave-override `processResponse` | `brave/chromium_src/ios/web/webui/crw_web_ui_scheme_handler.mm:51-104` | Нужен свой хук, если SAB нужен |
| Для JS-ответов включена i18n-замена | `brave/ios/web/webui/brave_webui_utils.mm` (`EnableReplaceI18nInJS`); `url_data_manager_ios_backend.mm:415-418` | Для zcash-core выключить, чтобы не трогать wasm-bindgen glue |
| Scheme handler проверяет `request.mainDocumentURL` | `crw_web_ui_scheme_handler.mm:48-94` | Загрузка Worker-скрипта и wasm из Worker'а под вопросом → спайк |
| Ресурсы zcash_core на iOS не пакуются | `components/brave_wallet_ui/BUILD.gn:13-55` (`!is_android && !is_ios`); `components/resources/brave_components_resources.grd:53-61` | Снять гарды |
| Скрытого WebState с WebUI на iOS нет. Ближайший паттерн — prerender: WebState без view, `SetWebUsageEnabled`, `SetKeepRenderProcessAlive`, `LoadIfNecessary` | `ios/chrome/browser/prerender/model/prerender_browser_agent.mm:700-737` | Хост делается по этому образцу |
| Delegate и `ProfileIOS` для лаунчера | `brave/ios/browser/brave_wallet/brave_wallet_service_factory.mm` (`BraveWalletServiceDelegateIos`, ~118; рядом `WalletWebViewRunner` — скрытый WKWebView) | Сюда идёт `CreateZCashCoreLauncher` |
| Инфраструктура integration-тестов WebUI с WebState | `brave/ios/web/webui/web_ui_inttest.mm`, `ios/web/public/test/web_test_with_web_state.h` | iOS-тесты хоста и страницы |
| Rust: дерево собирается заново на каждый вызов поверх `ShardStoreBackend`. `MemoryBackend` есть, но под `cfg(test)` | `rust/wasm/src/lib.rs` (`open_tree`); `rust/core/src/store.rs:58-93, 322-339` | Снапшот-режим — это новый backend поверх загруженных записей плюс дифф |

## Архитектура на iOS
```
Browser process (iOS)                         WebContent process (WKWebView, скрытый WebState)
ZCashCoreClient ──Remote<ZCashCore>──MojoFacade──► main thread: ZCashCoreImpl (TS)
  (тот же C++)                                       │ postMessage (секреты и снапшоты в сообщении вызова)
ZCashCoreTreeRunner ── режим kSnapshot*               ▼
ZCashShardStoreImpl::Snapshot / ApplyDelta         Worker: wasm core, SnapshotBackend
ZCashCoreHostControllerIOS (WebState, обычный ProfileIOS)
* или kSyncStore, если спайк подтвердит SAB
```

---

## Этап И0. Спайк на устройстве (go/no-go)
**Зачем:** часть вопросов из кода не решить, а от ответов зависят этапы И1 и И4.

**Что:** тестовая страница в тестовых ресурсах `brave/ios/web/test` плюс inttest рядом с `web_ui_inttest.mm`. Прогон на симуляторе, на минимальной поддерживаемой iOS и на текущей iOS (устройство).

**Проверяем:**
1. Скрытый `web::WebState` без view (паттерн prerender):
   - грузит `chrome-untrusted://` страницу;
   - выполняет JS, таймеры и Worker'ы, не будучи в окне;
   - что происходит при уходе приложения в фон и возврате.
2. Module Worker загружается из `chrome-untrusted://` через scheme handler. Задан ли `mainDocumentURL` для скрипта Worker'а и для `fetch`/xhr wasm из Worker'а.
3. С заголовками COOP `same-origin` и COEP `require-corp`, добавленными в `processResponse` (временный хак):
   - `crossOriginIsolated`;
   - `typeof SharedArrayBuffer`;
   - `new WebAssembly.Memory({shared:true})`;
   - пинг-понг `Atomics.wait`/`notify` между Worker'ом и страницей.
4. `trustedTypes` в целевых версиях WebKit.
5. Производительность и память wasm-ядра в WebContent-процессе:
   - `ProvingKey::build` (warmup);
   - пруфинг транзакции с 1, 2 и 4 actions;
   - `DecodeActions` на 1000 actions;
   - пик памяти и наличие jetsam.
6. Пропускная способность MojoFacade: round-trip и время на сообщения 1 КБ / 100 КБ / 1 МБ / 8 МБ в обе стороны.

**Готово, когда:** есть `wasm_ios_phase0_report.md` с ответами и решением, нужен ли снапшот-режим (И4) и какие хаки из п.2 становятся постоянными.

## Этап И1. Инфраструктура WebUI на iOS
**Зачем:** на iOS у страницы нет CSP и нет способа отдать COOP/COEP. Странице, которая держит секреты, это нужно.

**Как:**
- **CSP opt-in.**
  - В `BraveWebUIIOSDataSource` добавить `EnableContentSecurityPolicyHeader()`.
  - В `GetResponseInfo`/`StartRequest` (через существующий macro в `brave/chromium_src/ios/web/webui/url_data_manager_ios_backend.mm`) отправлять CSP для источников, которые его запросили.
  - Остальные WebUI не трогаем.
- **COOP/COEP** — только если И0 подтвердил SAB: `OverrideCrossOriginOpenerPolicy/EmbedderPolicy` в `BraveWebUIIOSDataSource` по образцу `GetContentSecurityPolicyFrameSrc` (`brave/chromium_src/ios/web/public/webui/url_data_source_ios.h`); заголовки выставлять в `GetResponseInfo`.
- **Загрузка Worker'а** (если И0 показал, что `mainDocumentURL` пуст): в `crw_web_ui_scheme_handler.mm` для `chrome-untrusted://zcash-core` пропускать same-origin запросы по `request.URL`.
- В `CreateAndAddWebUIDataSource` — параметр, чтобы выключить i18n-замену в JS.

**Готово, когда:** inttest проверяет, что у тестового источника есть CSP (и COOP/COEP, если нужны), а у остальных WebUI ответы не изменились.

## Этап И2. Ресурсы и страница
**Зачем:** html, бандлы и wasm должны попасть в iOS pak, а страница должна работать без SAB и с MojoFacade.

**Как:**
- **Пакеты:** снять `is_ios` из гардов в `components/brave_wallet_ui/BUILD.gn` и в `brave_components_resources.grd` для `IDR_BRAVE_WALLET_ZCASH_CORE_HTML`, сохранив `not is_android` до Android-этапа. Проверить, что `rust_to_wasm` (host toolchain) собирается в iOS-конфигурации.
- **HTML:** на iOS подключать `//resources/js/ios/web_ui.js` и `mojo_api.js`, как в `untrusted_conversation_frame.html`. Отдельный html-ресурс для iOS или условие на сборке.
- **`zcash_core_page.ts`:**
  - `trustedTypes` — по feature-detect;
  - **транспорт Worker'а** выбирается по `crossOriginIsolated`:
    - SAB-канал (`sync_channel.ts`), как сейчас;
    - или режим «секрет и снапшот в сообщении вызова» (И3, И4).
- **Worker:** в режиме без SAB секрет приходит в аргументах вызова. Его байты копируются в `secret_buf_ptr()` в памяти wasm, после чего JS-массив затирается `fill(0)`.

**Готово, когда:** в inttest страница на iOS грузится, вызывает `BindCore`, и `CalculateFee` проходит через настоящий wasm.

## Этап И3. Секреты байтами (union)
**Зачем:** на iOS shared memory нет (MojoFacade).

**Как:**
- **mojom:** `union ZCashCoreSecret { mojo_base.mojom.UnsafeSharedMemoryRegion region; array<uint8> bytes; };`. В `Finalize` и `DeriveOrchardAccounts` он заменяет `UnsafeSharedMemoryRegion`.
- **`ZCashCoreClient`:**
  - `ShareSecret` под `BUILDFLAG(IS_IOS)` создаёт `bytes`;
  - `SecretReply` для `bytes` не может проверить затирание и полагается на то, что страница затирает секрет (`checkWiped` уже бросает ошибку, если wasm не затёр буфер);
  - локальная копия затирается сразу после отправки (`crypto::SecureZeroBuffer`).
- **Страница:** обработка обоих вариантов union'а.
- **Документировать остаточные копии на iOS:**
  - буфер mojo-сообщения в браузере;
  - строка скрипта с JSON-массивом в JSC;
  - JS-массив до `fill`.

  Их ограничивает только время жизни процесса (idle-таймаут, перезапуск после lock). Сделать отдельный пункт security review.

**Готово, когда:**
- на desktop поведение и тесты не изменились (`SecretNotWipedByCore` и пр.);
- на iOS inttest `DeriveOrchardAccounts` даёт ключи, равные нативным;
- проба памяти wasm (`zcashCoreMemoryContainsForTesting`) не находит seed.

## Этап И4. Снапшот-режим ShardStore (если И0: SAB нет)
**Зачем:** без `Atomics.wait` wasm не может синхронно ждать браузер посреди операции shardtree.

**Как:**
- **Rust (`rust/core/src/store.rs`):**
  - вынести `MemoryBackend` из `cfg(test)` в `SnapshotBackend`:
    - заполняется снапшотом;
    - чтение записи, которой нет в снапшоте, — ошибка `NotInSnapshot`, а не `None`; так частичный снапшот не может дать неверный результат;
  - `diff()` выдаёт дельту:
    - изменённые и новые shards;
    - точку truncate shards;
    - cap, если изменился;
    - checkpoints: добавленные, изменённые, удалённые, truncate;
    - retained: добавленные и удалённые.
- **wasm (`rust/wasm/src/lib.rs`):** `tree_insert/witness/truncate_snapshot(tree, snapshot, …)` → `{result, delta}`. Внутри — `open_tree` поверх `SnapshotBackend`.
- **mojom:**
  - `ZCashCoreTreeSnapshot` (shards, cap, checkpoints, retained, плюс флаг «полный/частичный» и диапазон shard'ов);
  - `ZCashCoreTreeDelta`;
  - методы `TreeInsertWithSnapshot`, `TreeWitnessWithSnapshot`, `TreeTruncateWithSnapshot`.
- **C++ `ZCashShardStoreImpl`:**
  - `Snapshot(pool, scope)` читает storage:
    - insert — cap, все checkpoints, retained и shards с индексом от shard'а `start_position`;
    - witness — shard позиции, cap и checkpoints;
    - truncate — всё;
  - `ApplyDelta(pool, delta)` пишет в существующий overlay и проверяет дельту (размеры, адреса, монотонность). Дальше — тот же `Commit()` в одной SQLite-транзакции с нотами.
- **`ZCashCoreTreeRunner`:**
  - режим `kSnapshot` выбирается по `ZCashCoreLauncher::SupportsSyncStorage()`;
  - шаги: Begin → Snapshot (на sequence `OrchardSyncState`) → вызов core → ApplyDelta → Commit/End;
  - при `NotInSnapshot` один повтор с полным снапшотом.
- **Тестируемость на desktop:** снапшот-режим включается и на desktop тестовым флагом, поэтому основное покрытие — обычные unittest'ы и browser test'ы.

**Готово, когда:**
- Rust-тесты: snapshot+delta даёт то же, что `MemoryShardStore`, на insert, witness и truncate;
- C++ unittest `ZCashShardStoreImpl` Snapshot/ApplyDelta совпадает с live-режимом;
- browser test `ShardTreeMatchesNative` проходит в обоих режимах;
- в отчёте замер размеров снапшотов и дельт.

## Этап И5. Хост iOS
**Зачем:** запуск и жизненный цикл скрытой страницы на iOS, без `content/`.

**Как:**
- **`brave/ios/browser/brave_wallet/zcash_core/zcash_core_host_controller_ios.{h,mm}`:**
  - реализует `ZCashCoreLauncher` и `mojom::ZCashCoreHost`;
  - `Launch` создаёт `web::WebState` (`CreateParams(profile)`, обычный `ProfileIOS`), затем `SetWebUsageEnabled(true)`, `SetKeepRenderProcessAlive(true)`, `LoadURLWithParams(kUntrustedZCashCoreURL)`, `LoadIfNecessary()`, по образцу prerender;
  - если И0 покажет, что JS без окна троттлится, — скрытый view в окне, по образцу `WalletWebViewRunner`;
  - `WebStateObserver`: `RenderProcessGone` (jetsam, kill) и `WebStateDestroyed` → shutdown с охраной `launch_id_`, как на desktop;
  - одна страница на запуск; `BindCore` повторно — `ReportBadMessage`.
- **`ZCashCorePageBindingIOS`** (`web::WebStateUserData`): тот же контракт, что `ZCashCorePageBinding`. Только WebState лаунчера отдаёт `ZCashCoreHost`.
- **`brave/ios/browser/ui/webui/brave_wallet/zcash_core/zcash_core_ui_ios.{h,mm}`** (`web::WebUIIOSController`):
  - data source: CSP как на desktop (`default-src 'none'; script-src 'self' 'wasm-unsafe-eval'; worker-src 'self'; connect-src 'self'; …`), COOP/COEP при SAB, без i18n в JS;
  - `AddUntrustedInterface(url, ZCashCoreHost)` только при наличии binding'а; `RemoveUntrustedInterface` в деструкторе.
- **Регистрация:**
  - ветка `kUntrustedZCashCoreHost` в `brave_web_ui_controller_factory.mm` (`GetUntrustedWebUIIOSFactoryFunction` плюс `GetErrorCodeForWebUIURL`);
  - `BraveWalletServiceDelegateIos::CreateZCashCoreLauncher()` в `brave_wallet_service_factory.mm`.
- **Жизненный цикл приложения.** В фоне iOS может приостановить или убить WebContent. Клиент уже отвечает ошибкой и перезапускает хост при следующем вызове. Плюс по `UIApplicationDidEnterBackground` останавливать хост, если нет вызовов в полёте: это освобождает память и сокращает жизнь секретов.

**Готово, когда:** inttest проверяет:
- запуск, `BindCore`, вызов;
- kill WebContent-процесса → перезапуск → вызов успешен;
- обычная страница `chrome-untrusted://zcash-core/` в вкладке ничего не биндит.

## Этап И6. Тесты и замеры на iOS
- Существующие C++ unittest'ы (`*ZCash*`, `*Orchard*`, `KeyringService*`) на iOS-симуляторе. `ZCashWalletServiceCoreKeysTest` и снапшот-тесты — без изменений.
- **iOS inttest'ы** (по образцу `brave/ios/web/webui/web_ui_inttest.mm`) с настоящей страницей и wasm:
  - `CalculateFee`, `Propose`;
  - transparent-транзакция с upstream-верификацией;
  - `DeriveOrchardAccounts` (bytes), `DecodeActions` (Ironwood-блок 4192915);
  - дерево против нативного, в активном режиме;
  - restore кошелька через `KeyringService` → ключи из core.
- **Ручной testnet на устройстве:**
  - синхронизация с birthday;
  - shield, O→T, IW→IW;
  - уход в фон посреди синхронизации;
  - lock/unlock.
- **Замеры в отчёт:** пруфинг, decode, вызовы дерева на диапазон 1024 блоков, пик памяти.

## Этап И7. Флаг и включение
- В `brave/ios/browser/flags/about_flags.mm` добавить запись `brave-wallet-zcash-wasm-core`. По умолчанию выключен.
- Включать на Nightly после зелёных И6. Удаление нативного cxx-пути на iOS идёт вместе с этапом 8 общего плана, после стабилизации.

## Риски
| Риск | Смягчение |
|---|---|
| Нет `crossOriginIsolated`/SAB в WKWebView | Снапшот-режим (И4) |
| Медленный пруфинг в JSC или jetsam по памяти на старых устройствах | Замер в И0 как go/no-go; warmup по требованию; остановка хоста в фоне |
| Дорогой транспорт MojoFacade (base64/JSON) на больших блоках и снапшотах | Замер в И0; частичные снапшоты; разбиение `DecodeActions` на порции |
| Остаточные копии секретов в JS-мосте iOS | Короткая жизнь процесса, затирание везде, где мы управляем памятью; security review |
| Скрытый WebState троттлится или приостанавливается | Решение из И0 (скрытый view в окне); перезапуск по `RenderProcessGone` |
| Включение CSP на iOS ломает страницу | Только opt-in для наших источников |

## Проверка (по команде пользователя)
- desktop: `brave_components_unittests --filter='*ZCash*:*Zcash*:*Orchard*:*HDKeyZip32*:KeyringService*'` и `brave_browser_tests --filter='ZCashCore*'` — регрессий из-за union и снапшот-режима нет, снапшот-режим проходит те же тесты;
- iOS-симулятор: те же unittest'ы и новые inttest'ы хоста и страницы;
- устройство: спайк И0 и ручной testnet из И6.

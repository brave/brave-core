# Этап И5: хост на iOS — отчёт

## Что сделано
- **`BackgroundWebState`** (`components/background_web_contents/ios/`) — iOS-реализация интерфейса `BackgroundWebContents`, который его комментарий уже предусматривал ("iOS: would be implemented by a WKWebView-based equivalent"):
  - `web::WebState`, который никогда не показывается: view создаётся, но в окно не попадает;
  - `SetWebUsageEnabled` и `SetKeepRenderProcessAlive`, как у prerender;
  - колбэк `on_created` до начала загрузки (для user data);
  - delegate получает `kRendererGone` (WebContent-процесс умер), `kInvalidUrl` (страница ушла с URL) и `kClose` (WebState уничтожен).
- **`ZCashCoreHostControllerIOS`** (`ios/browser/brave_wallet/zcash_core/`) — `ZCashCoreLauncher` + `mojom::ZCashCoreHost`, по образцу desktop'ного `ZCashCoreHostController`:
  - обычный `ProfileIOS`, без OTR: на iOS единственный OTR-профиль — инкогнито пользователя;
  - `SupportsSyncStorage()` = `false`, поэтому tree-вызовы идут через снапшоты (И4);
  - одна страница на запуск, повторный `BindCore` → `ReportBadMessage`;
  - teardown после `kRendererGone` откладывается и защищён `launch_id_`;
  - по `UIApplicationDidEnterBackgroundNotification` хост останавливается, если нет вызовов в полёте и в очереди.
- **`ZCashCorePageBindingIOS`** (`WebStateUserData`) — тот же контракт, что `ZCashCorePageBinding`: `ZCashCoreHost` отдаёт только WebState лаунчера.
- **`UntrustedZCashCoreUI`** (`chrome-untrusted://zcash-core/`):
  - data source с CSP как на desktop, но без COOP/COEP;
  - CSP включён через opt-in И1, все директивы заданы явно;
  - без strings и без i18n-замены в JS;
  - `AddUntrustedInterface` — только при наличии binding'а.
  Зарегистрирован в `BraveWebUIControllerFactory` (`NewRegularProfileOnlyWebUIIOS`).
- **`BraveWalletServiceDelegateIos::CreateZCashCoreLauncher()`** возвращает `ZCashCoreHostControllerIOS`. Включается тем же `kBraveWalletZCashWasmCoreFeature`, что и на desktop; запись в iOS flags — И7.
- **`ZCashCoreLauncher::SetStopIfIdleCallback()`**. Клиент передаёт лаунчеру свой `OnIdle()` («остановить, если нет вызовов в полёте и в очереди»), лаунчер может его запустить. На desktop это no-op.
- Убран параметр `replace_i18n_in_js` из `CreateAndAddWebUIDataSource` (И1). Страница zcash-core создаёт data source напрямую, без strings, и он стал не нужен.

## Как устроено
- **Загрузка с `PAGE_TRANSITION_AUTO_BOOKMARK`.** iOS открывает app-specific (WebUI) URL только для переходов typed, generated или bookmark (`crw_wk_navigation_handler.mm`). С `AUTO_TOPLEVEL` навигация молча не начиналась: WebState оставался на `about:blank`.
- **Пайпы закрываются вместе с WebState.** На iOS mojo-пайпы страницы живут в `MojoFacade` в процессе браузера, при WebState. Поэтому смерть WebContent-процесса сама их не закрывает. Отложенный `ShutdownLaunch` уничтожает WebState, пайпы закрываются, клиент видит disconnect, и следующий вызов перезапускает хост.
- **Data source строится напрямую (`BraveWebUIIOSDataSource::CreateAndAdd`).** Странице не нужны strings, а `CreateAndAddWebUIDataSource` требует `ProfileIOS`. Без него controller работает и в inttest'е на `FakeBrowserState`.

## С какими проблемами столкнулись
| Проблема | Решение |
|---|---|
| Навигация на `chrome-untrusted://zcash-core/` молча не стартовала | `PAGE_TRANSITION_AUTO_BOOKMARK` (см. выше). Причину нашёл диагностический тест: `committed` пуст, `location` = `about:blank` |
| `ios/web/public/test:test_fixture` виден только `//brave/ios/web/*` | Тест хоста лежит в `ios/web/webui/` рядом с остальными zcash inttest'ами |
| Wallet `browser` не линковался в `ios_brave_web_inttests` (`BraveOnDemandUpdater`) | Зависимость на `brave_component_updater/browser:test_support`, которая линкует реализацию и не ограничена visibility. Это открыло в inttest'ах настоящие `ZCashCoreClient` и `ZCashCoreTreeRunner` |
| Chromium style: virtual с телом в заголовке | Реализации в `zcash_core_launcher.cc` |

## Изменения поведения
- **Desktop/Android:** без изменений. `SetStopIfIdleCallback` — no-op по умолчанию, параметр `replace_i18n_in_js` никто не использовал.
- **iOS:** при включённом `kBraveWalletZCashWasmCoreFeature` ZCash-кошелёк использует wasm core в скрытой странице. По умолчанию фича выключена.

## Не сделано / риски
- **Поведение в фоне на устройстве не проверено.** Как часто iOS приостанавливает или убивает WebContent и успевает ли остановка хоста по `DidEnterBackground` — это ручная проверка И6.
- Desktop не собирался (iOS-checkout): затронуты `zcash_core_launcher.{h,cc}` и `zcash_core_client.cc`.
- iOS-приложение целиком не собиралось. Собраны затронутые цели: `ios/browser/brave_wallet`, `ios/browser/brave_wallet/zcash_core`, `ios/browser/ui/webui`, `background_web_contents/ios`.

## Проверка
- Сборка (iOS simulator) `ios_brave_web_inttests`, `brave_components_unittests` и целей выше — OK. `gn check` для `//brave/ios/*`, `//brave/components/background_web_contents/*`, `//brave/components/brave_wallet/*` — OK.
- iPhone 17 Pro / iOS 26.2, `ZCashCoreHostIOSTest.*` — 4/4:
  - `LaunchBindAndCall`: первый вызов запускает скрытую страницу, она биндит ядро, fee 10000 из wasm, `SupportsSyncStorage()` = false;
  - `RelaunchesAfterWebContentProcessDies`: `SimulateWKWebViewCrash` → хост уходит, клиент отвязан, следующий вызов перезапускает и проходит;
  - `NotBoundInRegularTab`: та же страница в обычном WebState не получает `ZCashCoreHost`;
  - `ShardTreeMatchesNative`: порт desktop browser test'а. `ZCashCoreTreeRunner` в снапшот-режиме через настоящий хост, страницу и wasm даёт те же witnesses, что нативное дерево — после трёх порций insert и после rewind. Это первая end-to-end проверка И4, включая Rust-снапшот, который в юнит-тестах так и не запускался.
- `ZCashCoreClientTest.*` (новый `LauncherStopsIdleHost`), `ZCashShardStoreImplTest.*`, `ZCashWalletService*` — 61/61.

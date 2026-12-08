# Этап И2: ресурсы и страница на iOS — отчёт

## Что сделано
- **Пакеты.** `zcash_core_generated.pak` (бандлы страницы и Worker'а, wasm) и `IDR_BRAVE_WALLET_ZCASH_CORE_HTML` теперь собираются на iOS. Гарды сужены до `!is_android` / `not is_android`. `rust_to_wasm` в iOS-конфигурации собирается (проверено ещё в И0).
- **HTML.** `zcash_core.html` проходит через `preprocess_if_expr`, как `wallet_page.html`. На iOS подключаются `//resources/js/ios/web_ui.js` и `mojo_api.js`. На desktop результат прежний: те же теги, только через `preprocessed/`.
- **Страница (`zcash_core_page.ts`):**
  - `trustedTypes` — по feature-detect, без него URL Worker'а передаётся строкой;
  - транспорт Worker'а выбирается по `crossOriginIsolated && SharedArrayBuffer`. Есть — SAB-канал, как раньше. Нет (iOS) — секрет передаётся в сообщении вызова;
  - без канала tree-вызовы сразу отвечают ошибкой `no storage channel`, до И4.
- **Worker (`zcash_core_worker.ts`).** `init` без буфера означает режим без канала. `loadSecret` берёт секрет текущего вызова, копирует в `secret_buf_ptr()` и затирает. Если ядро секрет не взяло (вызов упал раньше), он затирается после вызова.
- **Inttest `ios/web/webui/zcash_core_page_inttest.mm`.** Настоящая страница в WebState без окна; data source с CSP как на desktop (через opt-in из И1); тестовый `ZCashCoreHost`.

## Как устроено
- Секрет без канала:
  - страница мапит region (на desktop; на iOS это появится в И3 как `bytes`);
  - копирует байты в новый `Uint8Array`, затирает region и закрывает его;
  - отправляет копию Worker'у с transfer'ом буфера, так что в потоке страницы копии не остаётся;
  - Worker копирует в буфер секрета wasm и затирает сообщение. Проверка `secretWiped` в wasm не изменилась.
- Ошибку JS-хранилища wasm-glue превращает в безымянную `BackendError`. Поэтому без канала страница отказывает tree-вызовам сама, с понятным текстом, а не запускает заведомо падающий вызов.

## С какими проблемами столкнулись
| Проблема | Решение |
|---|---|
| `<if expr="is_ios">` в `zcash_core.html` grit сам не обрабатывает | `preprocess_if_expr` в `zcash_core/BUILD.gn`. grd берёт файл из `preprocessed/`, зависимость в `components/resources:static_resources` |
| `TestFuture::Wait()` крутит только message loop, а ответы MojoFacade приходят через WebKit (NSRunLoop) | Результат ловит `TestFuture`, а ждём `IsReady()` в `WaitUntilConditionOrTimeout(..., run_message_loop=true, ...)` |
| `kUntrustedZCashCoreHost` объявлен в глобальном namespace, а не в `brave_wallet` | Исправлено в тесте |

## Изменения поведения
- **Desktop:** страница по-прежнему изолирована (COOP/COEP), так что выбирается SAB-канал и поведение не меняется. Изменились только feature-detect `trustedTypes` и путь HTML (теперь из preprocess). **Desktop в этой сессии не собирался и не тестировался**: здесь iOS-checkout. Нужен прогон `brave_browser_tests --filter='ZCashCore*'` в brave-core-3.
- **iOS:** ресурсы zcash-core попадают в `brave_wallet.pak` приложения. Страницу пока никто не открывает: хост — И5.

## Не сделано / риски
- Путь секрета без канала на iOS не проверен end-to-end. MojoFacade не передаёт `UnsafeSharedMemoryRegion`, так что `DeriveOrchardAccounts`/`Finalize` на iOS заработают после union'а `bytes` (И3). Тогда же — тест.
- Tree-вызовы на iOS отказывают до И4.

## Проверка
- `pnpm run build Debug --target_os=ios --target_arch=arm64 --target_environment=simulator --target=brave/ios/web:ios_brave_web_inttests` — OK (TypeScript страницы и Worker'а компилируется в этой сборке).
- iPhone 17 Pro / iOS 26.2:
  - `ZCashCorePageTest.CalculateFee` — страница грузится под CSP, `BindCore`, fee 10000 из wasm;
  - `ZCashCorePageTest.TreeCallFailsWithoutChannel` — `no storage channel`;
  - `WebUITest.*` — 5/5.

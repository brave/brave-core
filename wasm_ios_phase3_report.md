# Этап И3: секреты байтами — отчёт

## Что сделано
- **mojom.** `union ZCashCoreSecret { UnsafeSharedMemoryRegion region; array<uint8> bytes; }`. `Finalize(..., ZCashCoreSecret? orchard_sk)` и `DeriveOrchardAccounts(ZCashCoreSecret seed, ...)` используют его вместо `UnsafeSharedMemoryRegion`.
- **`ZCashCoreClient`:**
  - `ShareSecret` под `BUILDFLAG(IS_IOS)` создаёт `bytes`, на остальных платформах — `region` плюс mapping для проверки затирания;
  - `SecretReply` для `bytes` ничего не проверяет (mapping пуст);
  - новый `PendingSecret` держит секрет, пока вызов ждёт привязки ядра, и затирает `bytes` (`crypto::SecureZeroBuffer`), если вызов так и не ушёл.
- **Страница.** `Secret` над обоими вариантами union'а. `use()` выдаёт байты на один раз и затирает их вместе с источником (region — затирание и `close`; bytes — `fill(0)` массива из mojo). Секрет теперь затирается и тогда, когда Worker не поднялся (раньше region оставался незатёртым).
- **Тестовые ядра.** `InProcessZCashCoreForTesting` и fake в `zcash_core_client_unittest.cc` принимают оба варианта.
- **Тесты:**
  - `ZCashCoreClientTest.SecretTransport`: на iOS — bytes, иначе region;
  - `SecretNotWipedByCore` выключен на iOS: для bytes проверки нет по построению;
  - iOS inttest `ZCashCorePageTest.DeriveOrchardAccountsFromBytes`.

## Остаточные копии секрета на iOS (пункт security review)
Проверить, что страница затёрла секрет, на iOS нельзя. Затирается всё, чем управляем мы; остаётся то, что живёт до освобождения или сборки мусора:

**Браузер:**
1. Вектор в union'е: сгенерированный proxy забирает его, сериализует и освобождает без затирания.
2. Буфер mojo-сообщения.

**MojoFacade:**
3. Строка скрипта с JSON-массивом байтов и её копии в JSC.
4. Сообщение (`ArrayBuffer`), которое `mojo_api.js` собирает для биндингов.

**Страница:**
5. Временные объекты декодера биндингов до того, как `Secret.use()` затрёт массив.

Время их жизни ограничено жизнью WebContent-процесса: idle-таймаут клиента, остановка в фоне (И5), перезапуск. На desktop и Android ничего не меняется: там region, его затирание по-прежнему проверяется.

## С какими проблемами столкнулись
| Проблема | Решение |
|---|---|
| Сравнить ключи с нативной деривацией в iOS inttest: `internal:hd_key` тянет zcash rust group, а с ним `cxx_orchard_shard_tree_delegate` из wallet `browser`, и линк падает | Изменения visibility и зависимость откачены. Тест сверяет с zcash-test-vectors (префикс fvk) и проверяет размеры/различие ключей. Совпадение с нативом для того же wasm проверяет `zcash_core_browsertest.cc` на desktop |
| Полный фильтр `*ZCash*:*Zcash*:*Orchard*:...` на симуляторе: xcodebuild обрывает сессию через ~6 мин на нативных пруфинг-тестах (`OrchardBundleManagerTest`, `ZCashProvenTransactionTest`, ~100 с на тест в Debug) | Запущены наборы, которые используют изменённые клиент и тестовое ядро. Все ~150 тестов до обрыва прошли |
| xcodebuild печатает `TEST EXECUTE FAILED` после `[  PASSED  ]` (gtest-бинарь выходит до подключения XCTest) | Артефакт раннера, так было и раньше; результат — по выводу gtest |

## Изменения поведения
- **Desktop/Android:** без изменений по смыслу. Секрет по-прежнему идёт в region, затирание проверяется; поменялся только тип параметра в mojom. **Desktop не собирался** (iOS-checkout): нужен прогон `brave_components_unittests --filter='ZCashCoreClientTest.*:ZCashWalletService*'` и `brave_browser_tests --filter='ZCashCore*'` в brave-core-3.
- **iOS:** клиент шлёт bytes. Нативный путь iOS клиент не использует, пока не подключён лаунчер (И5).

## Проверка
- Сборка `brave/ios/web:ios_brave_web_inttests` и `brave/components:brave_components_unittests` (iOS simulator) — OK.
- iPhone 17 Pro / iOS 26.2:
  - `ZCashCorePageTest.*` (3/3) и `WebUITest.*` (5/5);
  - в `DeriveOrchardAccountsFromBytes`: fvk совпадает с zcash-test-vectors; проба памяти находит строку из data segment ядра, но не находит seed;
  - `ZCashCoreClientTest.*` (8/8), `ZCashWalletServiceCoreKeysTest.*`, `ZCashWalletServiceTxBuilderTest.*`, `ZCashWalletServiceUnitTest.*` — 51/51.

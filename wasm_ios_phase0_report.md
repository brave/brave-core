# Этап И0: спайк на iOS — отчёт

## Что сделано
- Spike-inttest `ios/web/webui/zcash_core_spike_inttest.mm` в `ios_brave_web_inttests`. Пять тестов, по одному на пункт плана; каждый пишет замеры в лог строками `zcash-spike <job>: <json>`.
- Отдельный Worker спайка `ios/web/test/zcash_spike/zcash_spike_worker.ts` (свой webpack-бандл с настоящим wasm-ядром). Он умеет отдавать пробы среды, Atomics ping-pong, тайминги и размер памяти wasm. Боевой `zcash_core_worker.ts` не тронут.
- Страница `ios/web/test/data/zcash_spike.{html,js}`: `chrome-untrusted://zcash-spike/`, MojoFacade (`mojo_api.js`) и legacy-биндинги тестового `zcash_spike.test-mojom` (`SpikeEcho`).
- Хост `chrome-untrusted://zcash-spike-coi/` — та же страница с COOP `same-origin` / COEP `require-corp`.
- «Временный хак в `processResponse`» сделан не в production-коде, а swizzle'ом `CRWWebUISchemeHandler` в тесте (`ScopedSchemeHandlerProbe`). Он же логирует каждый запрос с `mainDocumentURL` и итоговые заголовки ответа.
- В тестовый pak добавлены `ios_web_resources.pak`, `webui_resources.pak` и ресурсы спайка; в `resource_ids.spec` — диапазон `web-ui-zcash_spike`.

Прогон: симулятор iPhone 17 Pro, iOS 26.2 (самый старый runtime, совместимый с deployment target iOS 18), Debug, Mac на Apple Silicon. Все 5 тестов проходят.

## Ответы

### 1. Скрытый `web::WebState`
- WebState из `WebTestWithWebState` (view создан, но не в окне) грузит `chrome-untrusted://` страницу, выполняет JS и запускает Worker.
- Таймеры не троттлятся: 20 × `setTimeout(10)` — 217 мс.
- `requestAnimationFrame` идёт на 61 кадр/с; `visibilityState` = `visible`.
- **Уход в фон и возврат не проверены**: на симуляторе в inttest это не воспроизвести (WebContent приостанавливается по app state через RunningBoard, а не по нотификациям). Остаётся на ручную проверку на устройстве.

→ Скрытый view в окне (запасной вариант из И5) пока не нужен.

### 2. Module Worker и wasm через scheme handler
- `new Worker(..., {type: 'module'})` грузится: 260–280 мс до сообщения `loaded`, включая загрузку и компиляцию wasm.
- У запроса скрипта Worker'а и у XHR за `.module.wasm` из Worker'а `mainDocumentURL` = URL страницы. Существующая проверка в `crw_web_ui_scheme_handler.mm` их пропускает.

→ Хак с пропуском same-origin запросов по `request.URL` (И1) **не нужен**.

### 3. COOP/COEP, SharedArrayBuffer, Atomics
- Заголовки доходят до WebKit: в ответе на main document `zcash-spike-coi` есть `Cross-Origin-Opener-Policy: same-origin` и `Cross-Origin-Embedder-Policy: require-corp` (по логу swizzle).
- При этом и на странице, и в Worker'е `crossOriginIsolated` = `false`, а `typeof SharedArrayBuffer` = `undefined`. Ping-pong пропущен.
- `new WebAssembly.Memory({shared: true})` при этом создаётся. Но без глобального SAB и без cross-origin isolation передать такой буфер между Worker'ом и страницей нельзя, так что синхронный канал не построить.
- Почему WebKit не включает isolation для custom scheme, не выяснялось. Вероятно, isolation привязан к http(s)-источникам и process isolation.

→ **Снапшот-режим (И4) нужен.** COOP/COEP в И1 не нужны.

### 4. `trustedTypes`
- Есть в WebKit iOS 26.2, `createPolicy` работает. Политику для URL Worker'а можно оставить как на desktop (feature-detect всё равно оставить ради старых версий).
- На iOS 18 не проверено: runtime старше 26.2 с совместимым deployment target на машине нет.

### 5. Производительность wasm в WebContent (симулятор)
| Операция | Время | Память wasm после |
|---|---|---|
| загрузка Worker + wasm | 0.26 с | 2.5 МБ |
| `warmup` (`ProvingKey::build`) | 5.6 с | 33 МБ |
| пруф T→Ironwood, 1 output (2 actions) | 12.1 с | 101 МБ |
| пруф T→Ironwood, 2 outputs (2 actions) | 12.0 с | 101 МБ |
| пруф T→Ironwood, 4 outputs (4 actions) | 22.5 с | 143 МБ |
| `decode_actions`, 1000 Ironwood actions | 0.31 с | 143 МБ |

- Бандла на 1 action не бывает: Orchard/Ironwood дополняют бандл до 2 actions.
- Линейная память wasm только растёт: после пруфа на 4 actions это 143 МБ на весь срок жизни Worker'а.
- Для сравнения, desktop (V8, однопоточно): warmup 7.4 с, O→T на 4 actions 30–35 с. JSC на симуляторе не медленнее.
- **Память всего WebContent-процесса** (`phys_footprint` — метрика, по которой срабатывает jetsam). Снималась `footprint` раз в секунду во время `WasmPerformance`; скрипт — `/tmp/zcash_spike_mem/sample.sh`, вне репозитория.

  | Фаза | phys_footprint |
  |---|---|
  | страница, Worker, компиляция wasm | ~92–100 МБ (пик загрузки) |
  | после warmup | ~98 МБ |
  | пруфы на 2 actions | 156–166 МБ |
  | пруф на 4 actions, decode | **197–198 МБ (пик)** |

  Footprint после каждого пруфа не опускается: линейная память wasm не возвращается системе.

- **Оговорки:**
  - На симуляторе jetsam не применяется. Значит, видно, сколько памяти процесс просит, но не то, переживёт ли он лимит устройства. Лимит WebContent зависит от модели и объёма RAM; сравнивать надо на устройстве (старое и текущее).
  - Сборка Debug касается только кода Chromium. WebKit и JSC системные, а wasm собран cargo в release, так что по WebContent цифры репрезентативны.
  - Время на устройстве не измерено.
- **Смягчения**, если лимит окажется близко:
  - перезапуск Worker'а (или хоста) после пруфа, чтобы вернуть ~100 МБ линейной памяти;
  - остановка хоста в фоне (уже в И5).

### 6. Пропускная способность MojoFacade
| Размер | страница → браузер | браузер → страница | echo |
|---|---|---|---|
| 1 КБ | 27 мс | 31 мс | 31 мс |
| 100 КБ | 35 мс | 150 мс | 118 мс |
| 1 МБ | 101 мс | 1.27 с | 1.29 с |
| 8 МБ | 0.64 с | 10.0 с | 10.3 с |

- Маленький round trip — ~21 мс (50 echo за 1.04 с). Нижнюю границу задаёт поллинг фасада (`kPollRetryDelay` = 25 мс в `brave/chromium_src/ios/web/webui/mojo_facade.mm`).
- Направление браузер → страница стоит ~1.2 с/МБ: байты приходят строкой скрипта с JSON-массивом чисел. Страница → браузер (base64) — ~75 мс/МБ.
- В inttest UI-поток крутится только во время поллинга теста (каждые ~5 мс), так что латентность здесь немного завышена относительно приложения. Стоимость больших сообщений от этого почти не зависит.

→ Следствия для И4:
- снапшоты на вход должны быть маленькими (частичные снапшоты, а не всё дерево);
- `DecodeActions` бить на порции;
- если снапшоты всё равно будут в мегабайтах, стоит отдельной задачей перевести направление браузер → JS в фасаде на base64.

## Решения по результатам
- **И4 (снапшот-режим) нужен.** Синхронного SAB-канала на iOS нет.
- **И1:** COOP/COEP и пропуск Worker'а по `request.URL` не нужны. Остаются CSP opt-in и выключение i18n-замены в JS.
- **И5:** скрытый WebState без окна подходит. Скрытый view в окне — только если на устройстве в фоне что-то сломается.

## С какими проблемами столкнулись
| Проблема | Решение |
|---|---|
| Зависимость на `brave_wallet/browser:test_support` (ради `zcash_tx_test_data.h`) тянет весь кошелёк, линк падает на `BraveOnDemandUpdater` | Три hex-константы фикстуры скопированы в тест |
| Ожидание через `WaitUntilConditionOrTimeout` без прокачки message loop: страница не грузилась, data source не отвечал | Флаг `run_message_loop=true` у iOS wait util (так же делает существующий `WebUITest`). `TestFuture` здесь не подходит: ждём состояние WebKit, а не callback |
| Legacy mojo JS переводит namespace в camelCase: `brave.zcashSpike.mojom` | Исправлено в странице |
| В шелле по умолчанию Node 24, сборка требует ≥ 26.13.1 | Сборка с `~/.nvm/versions/node/v26.14.0` в PATH |

## Не сделано / риски
- Фон/возврат и jetsam (переживёт ли WebContent пик ~200 МБ) — только на устройстве. Пиковый footprint на симуляторе измерен (раздел 5).
- iOS 18 и текущая iOS (27.2): на машине нет симулятора iOS 27.2, а iOS 18 runtime не установлен.
- Spike-код (тест, Worker, страница, mojom) — прототип. Решить, оставлять ли его в репозитории после И2, где появится настоящая страница.

## Проверка
- `pnpm run build Debug --target_os=ios --target_arch=arm64 --target_environment=simulator --target=brave/ios/web:ios_brave_web_inttests` — OK.
- `iossim ... --gtest_filter=ZCashCoreSpikeTest.*` на iPhone 17 Pro / iOS 26.2 — 5/5. Финальный прогон `MojoFacadeThroughput` — с поллингом раз в 5 мс.
- `WebUITest.*` в том же бинаре — 4/4.

# Этап И1: инфраструктура WebUI на iOS — отчёт

## Что сделано
По итогам И0 объём этапа сократился: COOP/COEP не дают `crossOriginIsolated`, а запросы Worker'а и wasm уже несут `mainDocumentURL`. Сделаны два оставшихся пункта:
- **CSP opt-in.** Источник, вызвавший `BraveWebUIIOSDataSource::EnableContentSecurityPolicyHeader()`, отдаёт заголовок `Content-Security-Policy`. Остальные WebUI не меняются: CSP не отправляется, как и раньше.
- **Выключение i18n-замены в JS.** У `brave::CreateAndAddWebUIDataSource` появился параметр `replace_i18n_in_js` (по умолчанию `true`, вызовы не менялись).

## Как устроено
- `chromium_src/ios/web/public/webui/url_data_source_ios.h`: в `URLDataSourceIOS` добавлен виртуальный `ShouldAddContentSecurityPolicy()` (тем же macro, что и `GetContentSecurityPolicyFrameSrc`). Реализация по умолчанию в `chromium_src/ios/web/webui/url_data_source_ios.mm` возвращает `false`, то есть поведение upstream (TODO crbug.com/502503860) сохраняется.
- `chromium_src/ios/web/webui/url_data_manager_ios_backend.mm`: существующий macro на `ShouldDenyXFrameOptions` вызывает `job->set_add_content_security_policy(source->source()->ShouldAddContentSecurityPolicy())`. Это происходит после upstream'ового `set_add_content_security_policy(false)`.
- Тело заголовка не новое: `GetResponseInfo` склеивает `GetContentSecurityPolicyObjectSrc()` (в `BraveURLDataSourceIOS` — все директивы с override'ами, как на desktop) и frame-src. Дальше Brave-override `processResponse` передаёт заголовки в WebKit.
- `BraveWebUIIOSDataSource::BraveInternalDataSource::ShouldAddContentSecurityPolicy()` возвращает флаг родителя.

## С какими проблемами столкнулись
| Проблема | Решение |
|---|---|
| `BraveURLDataSourceIOS::GetContentSecurityPolicy` определяет untrusted-источник по `GURL(GetSource()).SchemeIs(chrome-untrusted)`. На iOS источники называются по host (`zcash-core`), так что проверка никогда не срабатывает, и untrusted-умолчания (`default-src 'self'`, `script-src chrome-untrusted://resources 'self'`, `base-uri`/`form-action 'none'`) не применяются | Пока CSP не отправлялся, это ни на что не влияло. Сейчас не исправлено. В комментарии к `EnableContentSecurityPolicyHeader()` сказано, что источник с opt-in должен явно override'ить все нужные директивы. Для zcash-core (И5) это так и задумано: полный список, как на desktop |
| Предыдущие вызовы `clang-format` в этой сессии шли по неверному пути и молча не форматировали | Отформатировано `buildtools/mac_arm64-format/clang-format`, изменения только в пробелах |

## Изменения поведения
- Нет: ни один существующий источник не включает CSP, а у всех вызовов `CreateAndAddWebUIDataSource` i18n-замена остаётся включённой.

## Не сделано / риски
- Untrusted-умолчания CSP для источников, названных по host (см. выше). Если станет нужно, можно отдельной задачей хранить scheme в `BraveWebUIIOSDataSource` (как `supported_scheme_`) и проверять его.
- Собран только `ios_brave_web_inttests`, iOS-приложение целиком не собиралось. Изменения в `chromium_src/ios/web` попадают в этот бинарь, сигнатура `CreateAndAddWebUIDataSource` обратно совместима.

## Проверка
- `pnpm run build Debug --target_os=ios --target_arch=arm64 --target_environment=simulator --target=brave/ios/web:ios_brave_web_inttests` — OK.
- iPhone 17 Pro / iOS 26.2: `WebUITest.*` — 5/5. Новый `ContentSecurityPolicyOnlyWhenEnabled`: `eval` разрешён на странице без opt-in и заблокирован на `testwebui://testwebui-csp` с opt-in (политика по умолчанию без `'unsafe-eval'`).
- `ZCashCoreSpikeTest.{HiddenWebStateEnvironment,WorkerLoads,MojoFacadeThroughput}` — 3/3, без регрессий.

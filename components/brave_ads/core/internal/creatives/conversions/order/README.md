# Order extraction

Extracts an order ID and/or order value from a checkout or thank-you page,
so a conversion report can include them. This document answers, for a given
page: does extraction apply, what configuration applies, how extraction
proceeds in the renderer, what comes back to the browser, and what
validation applies.

## Does extraction apply to this page?

A campaign conversion (`campaign_conversion_database_table.h`) requests
extraction via `should_extract_id`/`should_extract_value`, matched against a
page the same way a conversion itself is matched, in
`GetOrderExtraction` (`order_extraction_patterns_matcher.cc`):

1. The campaign conversion must have `should_extract_id` or
   `should_extract_value` set (`IsOrderExtractionEnabled`).
2. The tab's current URL, the page actually scraped, must match either
   `checkout_url_pattern` or `thank_you_url_pattern` (`MatchesUrl`). Which
   one matched decides the page's `OrderExtractionPageType` (`kCheckout`
   or `kThankYou`).
3. The tab must have an ad event for that campaign, within its observation
   window, that's actually allowed to convert
   (`HasAdEventWithinObservationWindow`, reusing
   `IsAllowedToConvertAdEvent`).

More than one campaign conversion can match the same page. Extraction
requests a field if *any* matching campaign wants it (OR across all
matches). Matched page types are recorded separately per field
(`OrderExtractionInfo::matched_id_page_types`/`matched_value_page_types`),
built only from campaigns requesting that field, so an ID-only campaign
matching as checkout can't pull in a selector meant for a value-only
campaign matching the same page as thank you.

`should_extract_id`/`should_extract_value` both false, or no match, means no
DOM walk happens at all.
`Conversions::MaybeGetOrderPatternsForCampaignConversionsCallback` and
`Conversions::MaybeGetOrderPatternsForAdEventsCallback` short-circuit before
patterns are even sent, and `AdsTabHelper::MaybeGetOrderPatternsCallback`
returns early too, so no renderer round trip happens either way.

## Where does the configuration come from?

Patterns live in the `order_extraction_patterns` resource, loaded from the
sponsored content component's `conversion-config.json`
(`order_extraction_patterns_resource.cc`,
`order_extraction_patterns_json_reader.cc`). Shape, under
`conversions.order`:

```jsonc
{
  "conversions": {
    "order": {
      "id": {
        "regex": { "patterns": { "en": "..." } },
        "search": {
          "defaultMaxCombinedTextLengthInBytes": 2000,
          "defaultMaxDescendantDepth": 3
        },
        "validation": { "defaultPattern": "..." }
      },
      "value": {
        "regex": {
          "currency": { "USD": "...", "EUR": "..." },
          "keyword": { "en": "..." }
        },
        "search": { "defaultMaxAncestorDepth": 3 }
      },
      "sites": {
        "example.com": {
          "id": {
            "checkout": [{ "selector": "...", "pattern": "..." }],
            "thankYou": [{ "selector": "..." }],
            "search": { "maxDescendantDepth": 4 },
            "validation": { "pattern": "..." }
          },
          "value": {
            "checkout": [{ "selector": "...", "attributeName": "..." }],
            "search": { "maxAncestorDepth": 2 }
          }
        }
      }
    }
  }
}
```

A missing or malformed resource yields empty patterns
(`OrderExtractionPatternsResource::GetPatterns`), so extraction does
nothing until a valid resource loads.

### Per-site resolution

One site is resolved up front, in `order_extraction_patterns_util.cc`, and
every per-site setting for both ID and value extraction comes from that
one site:

- `BuildSiteCandidates(url)` builds one ordered list, from the full host down
  to the registrable domain, most specific first (`a.b.example.com`, then
  `b.example.com`, then `example.com`).
- `ResolveSiteForCandidates` walks that list once, across both the ID and
  value components, and returns the first candidate overridden in *either*
  one. This keeps one site's selectors, validation pattern, and search
  bounds together, rather than letting each field independently pick a
  different site level.
- `ResolveSelectorsForSite`/`ResolveValidationPatternForSite`/
  `ResolveSearchBoundForSite` then look up that one resolved site directly.
  A field the resolved site doesn't override falls back to the top-level
  `default*` value, never to a less specific site's override for that
  field.
- Selectors are also filtered to the page types actually matched for this
  tab and field (`matched_id_page_types`/`matched_value_page_types` above),
  so a `checkout`-only selector is never used on a thank-you page and vice
  versa.

## How does the renderer extract?

`OrderExtractor::ExtractOrder` (`content/renderer/order_extractor.cc`) is
the entry point, called once per `AdsTabHelper`-triggered request.
`OrderFetcher::FetchOrder` (`content/browser/order_fetcher.cc`) owns this
round trip; a call while an earlier one is still in flight replaces its
`OrderFetchHelper`, abandoning that earlier fetch so its callback never
runs (`order_fetcher.h:40-41`). For each of ID and value, independently:

- **ID** (`order_id_extractor_util.cc`): try each configured selector first
  (`MaybeResolveIdSelector`); a selector only narrows *which* text counts as
  a candidate (via its own `pattern`, if any), it never decides validity.
  If no selector produces a validated ID, fall back to matching `id.regex`
  patterns against individual text nodes, then against combined
  multi-element text up to the configured search bounds
  (`MaybeFindCapturedIdUsingRegexes`).
- **Value** (`order_value_extractor_util.cc`): similar selector-first,
  regex-fallback structure, additionally resolving a currency from
  `value.regex.currency` by searching sibling/ancestor text around the
  matched price.

Every candidate ID is re-validated against the resolved
`id.validation_pattern` before being accepted
(`MaybeValidateId`/`MaybeResolveIdSelector`), a renderer-side pre-filter,
not the final check (see below).

## What validates the result, and where?

The renderer's validation is a convenience filter, not the safety boundary.
The browser is: `OrderFetcher::ValidateExtractedOrderAndRunCallback`
(`content/browser/order_fetcher.cc`) decides whether an extracted ID or
value is kept, after the renderer replies:

- Discards the ID if `should_extract_id` is false, and the value and
  currency if `should_extract_value` is false, regardless of what the
  renderer returned; the renderer is not trusted to honor what was
  actually requested.
- Discards any field exceeding `kMaxExtractedOrderFieldLength`.
- Re-validates the ID against `id.validation_pattern` with RE2, the final
  check; a selector's own `pattern` has no say here. With no pattern to
  check against, the ID can't be verified, so it's discarded rather than
  trusted unchecked.
- Discards an ID or value that matches a valid credit card number
  (`autofill::IsValidCreditCardNumber`), since extraction could otherwise
  pick up sensitive payment data instead of an order identifier.
- Re-validates the value against `kOrderValueValidationPattern`; discards
  the currency alongside a discarded or missing value, since a currency
  without a value is meaningless. A remaining currency is itself
  re-validated against `kCurrencyCodeValidationPattern`.

The value is sent as the raw matched substring (`MaybeExtractBareNumber`,
`order_value_extractor_util.cc`), whichever of `.`/`,` the page itself used
as the decimal and grouping separators, alongside the matched currency
code. The browser does not normalize it to a canonical decimal format;
interpreting it per-currency is a server-side responsibility, the same way
same-site enforcement for `checkout_url_pattern`/`thank_you_url_pattern` is.

## What happens to the result?

A validated ID/value/currency is cached on the tab, keyed by campaign ID
(`TabInfo::extracted_orders_by_campaign_id`, `AdsTabHelper::FetchOrderCallback`
→ `AdsService::NotifyOrderExtractionHasResolved` →
`TabManager::OnNotifyOrderExtractionHasResolved`). Each resolved field is
written only into the slots of the campaigns that asked for that field
(`id_extraction_campaign_ids`/`value_extraction_campaign_ids`), so an order
extracted for one campaign can never attach to a different, unrelated
campaign matching the same tab.

The cache is keyed implicitly to the tab's current domain: `TabManager`
clears every campaign's slot whenever the tab navigates to a different
domain or closes (`tabs/tab_util.h`'s `IsSameDomainOrHost`/
`ShouldClearExtractedOrder`), and clears it only *after* notifying
observers of the navigation, so a conversion flushed by that same
navigation still sees the order that was there before the domain changed.
`Conversions::Convert` only attaches a cached field to a converting ad
event if that event's own campaign has a slot in the cache, and only the
field that campaign's conversion setting actually asked for.

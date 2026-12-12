# Order extraction

Scrapes an order ID and/or order value from a checkout or thank-you page, so
a conversion report can include them. This document answers, for a given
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
matches), and records every page type matched into
`OrderExtractionInfo::matched_page_types`.

`should_extract_id`/`should_extract_value` both false, or no match, means no
DOM walk happens at all
(`Conversions::MaybeGetOrderPatternsForCampaignConversionsCallback` and
`Conversions::MaybeGetOrderPatternsForAdEventsCallback` short-circuit).

## Where does the configuration come from?

Patterns live in the `order_extraction_patterns` resource, loaded from the
ads component's `conversion-config.json`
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
(`OrderExtractionPatternsResource::GetPatterns`); extraction never falls
back to a compiled-in default.

### Per-site resolution

Every per-site setting (selectors, the ID validation pattern, search bounds)
is resolved the same way, in `order_extraction_patterns_util.cc`:

- `BuildSiteCandidates(url)` builds one ordered list, from the full host down
  to the registrable domain, most specific first (`a.b.example.com`, then
  `b.example.com`, then `example.com`).
- `ResolveSiteForCandidates` walks that list once and picks the first
  candidate that has any ID or value override, shared across both. There's
  no merging across levels; a more specific site's settings don't inherit
  from, or combine with, a less specific one's.
- `ResolveSelectorsForSite`/`ResolveValidationPatternForSite`/
  `ResolveSearchBoundForSite` each look up only that one resolved site. A
  field the resolved site leaves unset falls back to the top-level
  `default*` value, even if a less specific candidate would have set it.
- Selectors are also filtered to the page types actually matched for this
  tab (`matched_page_types` above), so a `checkout`-only selector is never
  used on a thank-you page and vice versa.
- Absent, empty, and zero are not interchangeable. An absent `validation`
  `pattern` (default or per-site) falls back as described above, ending in
  no pattern at all if neither is set. An *empty* `pattern`, default or
  per-site, is rejected at parse time and fails the whole resource update
  (`MaybeParseValidationPattern`), so one can never reach resolution. A
  search bound, by contrast, has no such rejection: `0` is accepted and
  parsed as a real override distinct from an absent one, and means search
  nothing for that bound, rather than falling back to the default.

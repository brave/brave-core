# Conversions

When launching campaigns, advertisers select specific actions. When a user triggers an action, it is counted as a conversion. Conversions include making a purchase or signing up for a newsletter.

| type  | explanation  |
|---|---|
| view-through  | View-through conversions occur when a user is exposed to an ad viewed impression and later completes a desired action, such as making a purchase or filling out a form  |
| click-through  | Click-through conversions occur when a user clicks on an ad and later completes a desired action, such as making a purchase or filling out a form  |

## Architecture

This diagram shows how a page visit becomes an attributed conversion,
including reading the order ID and order value from the checkout or thank
you page when a campaign's own conversion settings ask for it.

`CampaignConversionInfo`, `AdEventInfo`, the confirmation queue, and the
last successfully validated conversion patterns are persisted and survive a
browser restart. The pending order extraction cache and the `TabInfo`
per-campaign order ID/value cache below are in-memory only and do not
survive a browser restart or tab close, but that is not data loss, since
revisiting a matching page before converting re-extracts it, including when
a restored tab reopens the same page on browser launch.

The conversion check (`Conversions::MaybeConvert`) and order extraction
(`Conversions::MaybeGetOrderPatterns`) each fetch campaign conversions and
ad events independently; neither reuses the other's fetch, and a navigation
revisiting the same URL before an earlier fetch resolves does not confuse
the two, since each fetch carries its own closure state rather than being
keyed by URL.

The conversion check partitions matching campaign conversions by campaign,
not by page (`Conversions::GetCampaignConversionsAndAdEventsForConversionCheckCallback`).
A campaign not requiring order extraction converts immediately. A campaign
that does becomes a `PendingConversionInfo`, keyed by tab, held back until
its order extraction resolves (`Conversions::OnTabExtractedOrder` resuming
`Conversions::FinishOrderExtraction`). If the tab navigates away or closes
first, the held-back campaigns still convert, but with whatever order
details resolved by then, since extraction for the page they were waiting
on can never resolve afterward.

A restored tab never reaches the conversion check, since `TabManager` does
not notify a restored tab's navigation, but its own order extraction
request still runs, scoped to extraction only.

Each campaign keeps its own entry in the tab's extracted order cache
(`TabInfo::extracted_orders_by_campaign_id`), so a value extracted on the
checkout page stays available for a conversion decided on the thank you
page, even when the thank you page's own extraction finds nothing
(`TabManager::OnNotifyOrderExtractionHasResolved` never clears a previously
resolved field just because a later page lacks it). A campaign's entry is
cleared only once that campaign's conversion succeeds
(`Conversions::RecordAdEventCallback` calling
`TabManager::ClearExtractedOrderForCampaignIfUnchanged`), and only if
nothing has written to that entry since the conversion attempt read it
(`TabManager::MaybeGetExtractedOrderSequenceNumberForCampaign`), so a later
checkout's details are never destroyed by an earlier attempt's delayed
cleanup. No
conversion, or a failed one, leaves it untouched for the next attempt to
use. An order extracted for a campaign that never converts, e.g. an
abandoned checkout, is not actively cleaned up; it is overwritten by that
campaign's next real extraction, or cleared by a domain change or tab
close.

`AdsTabHelper` retains a pending order extraction's resolved fields across
a navigation or tab close that would otherwise discard them unreported
(`AdsTabHelper::MaybeNotifyOrderExtractionHasResolved`), and reports
whatever resolved so far instead.

A solid arrow is a direct dependency or control flow step. A dashed arrow
is a secondary, asynchronous, or optional relationship, such as config
delivery or a cache read/write that is not itself the main flow. A
double-headed arrow is a synchronous round trip, such as a mojo call and
its reply.

```mermaid
%%{init: {"flowchart": {"nodeSpacing": 60, "rankSpacing": 90, "curve": "basis"}}}%%
flowchart TB
  User(["User visits a page, or focuses a credit card field"])
  Component(["Sponsored content component updates"])

  subgraph Renderer["content/renderer/"]
    Extractor["OrderExtractor"]
  end

  subgraph ContentBrowser["content/browser/"]
    Fetcher["OrderFetcher"]
  end

  subgraph Browser["browser/brave_ads/"]
    TabHelper["AdsTabHelper"]
    CreditCardObserver["CreditCardFieldFocusObserver"]
    Flush["MaybeNotifyOrderExtractionHasResolved reports whatever order details resolved so far"]
  end

  subgraph ConversionsCore["core/internal/user_engagement/conversions/"]
    Conversions["Conversions"]
    PendingCache[("Pending conversions, held back per tab awaiting order extraction (in-memory, not persisted)")]
    UrlPatternMatch{"Does the page's URL match a campaign's thank you URL pattern?"}
    PartitionBuckets["Partition matching campaigns into buckets, by campaign, not by page"]
    RequiresExtraction{"Does this campaign's bucket require order extraction?"}
    Matched{"Matched ad event within the observation window?"}
    CampaignGate{"Was an order extracted for this ad event's own campaign?"}
    FieldGate{"Did this campaign request the order ID, the order value, or both?"}
    RecordAdEvent["Record the conversion ad event"]
    RecordSucceeded{"Did recording the ad event succeed?"}
    ClearOrder["ClearExtractedOrderForCampaignIfUnchanged erases this campaign's cached order, unless a newer extraction has already overwritten it"]
    BuildConversion["Build the ConversionInfo, attaching whichever extracted order fields this campaign requested"]
    NoMatch(["Not a conversion"])
    NotConverted(["Not converted, ad event kept for the next attempt to retry"])
  end

  subgraph OrderExtractionGroup["core/internal/creatives/conversions/order/"]
    Schema["Conversion patterns, defaulting until a pref or sponsored content value loads"]
    PatternsPref[("Last successfully validated conversion patterns, persisted")]
    CampaignMatch{"Matches a campaign wanting order extraction, with a pending ad click or view?"}
    NoExtract(["No matching campaign, nothing extracted"])
    ExtractIdGate{"Is order ID extraction enabled for this campaign?"}
    NoId(["This campaign does not need the order ID"])
    ExtractValueGate{"Is order value extraction enabled for this campaign?"}
    NoValue(["This campaign does not need the order value"])
  end

  subgraph CampaignConversionsGroup["core/internal/creatives/conversions/"]
    CampaignConversions[("Campaign conversion settings (persisted)")]
  end

  subgraph AdEventsGroup["core/internal/user_engagement/ad_events/"]
    AdEvents[("Ad events (persisted)")]
  end

  subgraph Tabs["core/internal/tabs/"]
    TabManagerNode["TabManager"]
    TabInfoCache[("TabInfo order ID/value cache, per campaign (in-memory, not persisted)")]
  end

  subgraph AdUnits["core/internal/ad_units/"]
    AdHandlerNode["AdHandler"]
  end

  subgraph AccountGroup["core/internal/account/"]
    Account["Account"]
    Queued(["Queued for confirmation, handled the same as any other ad event"])
  end

  Component -.-> Schema
  Schema -.-> PatternsPref
  PatternsPref -.-> Schema
  User --> TabHelper
  User -.-> CreditCardObserver
  CreditCardObserver --> TabHelper

  %% Order extraction request, fetching campaign conversions and ad events
  %% for itself, independent of the conversion check below.
  TabHelper --> Conversions
  Conversions --> CampaignConversions
  CampaignConversions --> AdEvents
  AdEvents --> CampaignMatch
  CampaignMatch -->|No| NoExtract
  CampaignMatch -->|Yes| ExtractIdGate
  CampaignMatch -->|Yes| ExtractValueGate
  ExtractIdGate -->|No| NoId
  ExtractIdGate -->|Yes| Fetcher
  ExtractValueGate -->|No| NoValue
  ExtractValueGate -->|Yes| Fetcher
  Schema -.-> Fetcher
  Fetcher <--> Extractor
  Fetcher --> TabHelper
  TabHelper --> TabManagerNode
  TabManagerNode -.-> TabInfoCache
  TabHelper --> Flush
  Flush --> TabManagerNode

  %% Conversion checking, on the tab's own navigation notification, fetches
  %% campaign conversions and ad events for itself, independent of any
  %% extraction request above.
  TabManagerNode --> Conversions
  CampaignConversions --> UrlPatternMatch
  UrlPatternMatch -->|No| NoMatch
  UrlPatternMatch -->|Yes| PartitionBuckets
  PartitionBuckets --> RequiresExtraction
  RequiresExtraction -->|No| Matched
  RequiresExtraction -->|Yes| PendingCache
  AdEvents --> Matched
  Matched -->|No| NoMatch
  Matched -->|Yes| CampaignGate
  TabInfoCache --> CampaignGate
  CampaignGate -->|No| RecordAdEvent
  CampaignGate -->|Yes| FieldGate
  FieldGate --> RecordAdEvent
  RecordAdEvent --> RecordSucceeded
  RecordSucceeded -->|No| NotConverted
  RecordSucceeded -->|Yes| ClearOrder
  ClearOrder -.-> TabInfoCache
  ClearOrder --> BuildConversion
  BuildConversion --> AdHandlerNode
  PendingCache -.->|Order extraction resolved, or interrupted by the next navigation or close| Matched
  AdHandlerNode --> Account
  Account --> Queued
```

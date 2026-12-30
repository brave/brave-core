# Architecture and Code Organization

<a id="ARCH-001"></a>

## Chromium Dependency Layer Hierarchy

All Chromium code is organized into layers with strict downward-only
dependencies. **Code in a lower layer must never depend on a higher layer.**

```
┌─────────────────────────────────────────────────────┐
│  //chrome, //android_webview, //ios, ...            │  ← Embedders (top-level apps)
├─────────────────────────────────────────────────────┤
│  //components                                       │  ← Optional reusable features
├─────────────────────────────────────────────────────┤
│  //content (Content API)                            │  ← Multi-process web platform
├─────────────────────────────────────────────────────┤
│  //net, //ui, ...                                   │  ← Core libraries
├─────────────────────────────────────────────────────┤
│  //base                                             │  ← Foundation
└─────────────────────────────────────────────────────┘
```

**Key rules:**

- Dependencies flow **downward only** — never upward
- `//components` is for optional features shared across multiple embedders
  (Chrome, Android WebView, iOS, etc.)
- Components may depend on `//content`, `//net`, `//base`, and other components
  — but never on embedder code (`//chrome`, `//android_webview`)
- Components shared with iOS must either have **zero `//content` dependencies**
  or use a **layered component structure** (`core/` + `content/`)
- In Brave: `brave/browser/` is the embedder layer, `brave/components/` is the
  components layer. The same downward-only rules apply.

---

<a id="ARCH-002"></a>

## ❌ No Layering Violations - Components Cannot Depend on Browser

**Code in `components/` must never use `g_browser_process` or depend on
`brave/browser/`.**

This is a Chromium layering violation. Components are lower-level and must not
reference browser-layer code. Fix by passing dependencies via injection
(constructor params, `Init()` methods, callbacks).

**BAD:**

```cpp
// ❌ WRONG - components/ code using g_browser_process
// In components/p3a/p3a_service.cc
void P3AService::Init() {
  url_loader_factory_ =
      g_browser_process->shared_url_loader_factory();  // Layering violation!
}
```

**GOOD:**

```cpp
// ✅ CORRECT - dependency injected via Init()
// In components/p3a/p3a_service.cc
void P3AService::Init(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory) {
  url_loader_factory_ = url_loader_factory;
}
```

Similarly, code in `components/safe_browsing/` cannot have `brave/browser/`
deps. Separate browser-dependent callbacks from component code.

**Specific rules:**

- Never use `Profile` in components - pass `PrefService` instead (use
  `user_prefs::UserPrefs::Get(browser_context)`)
- Never include `brave/browser/` or `chrome/browser/` from `components/`
- Use `BrowserContext` instead of `Profile` in components

---

<a id="ARCH-003"></a>

## ✅ Pass the Most Specific Dependency, Not "Bag of Stuff" Objects

**Always pass the most fundamental object a function actually needs, not a
broader object it could extract it from.** This follows from the Chromium
componentization cookbook: "Pass the most fundamental objects possible, rather
than passing more complex 'everything' or 'bag of stuff' objects."

```cpp
// ❌ WRONG - passing Profile when only prefs are needed
void MyComponent::Init(Profile* profile) {
  enabled_ = profile->GetPrefs()->GetBoolean(kMyPref);
}

// ✅ CORRECT - pass only what's needed
void MyComponent::Init(PrefService* prefs) {
  enabled_ = prefs->GetBoolean(kMyPref);
}
```

This also applies when an object is passed in only to look up another service
from it. If a class holds a `Profile*` solely to call
`SomeService::Get(profile)`, inject the service instead — the class doesn't
depend on `Profile`, only on the service.

```cpp
// ❌ WRONG - holding Profile only to fetch another service
BraveExtensionService::BraveExtensionService(Profile* profile)
    : profile_(profile) {}

void BraveExtensionService::OnMalwareListUpdated() {
  ExtensionSystem* extension_system = ExtensionSystem::Get(profile_);
  // ...only ever used to reach extension_system
}

// ✅ CORRECT - inject the service actually needed
BraveExtensionService::BraveExtensionService(ExtensionSystem* extension_system)
    : extension_system_(extension_system) {}
```

Common substitutions:

- `Profile*` → `PrefService*` (when only prefs are needed)
- `Profile*` → `BrowserContext*` (in components)
- `BrowserContext*` → `scoped_refptr<URLLoaderFactory>` (when only network is
  needed)
- `Profile*` → the specific service you fetch (e.g. `ExtensionSystem*`), when
  `Profile` is used only as a lookup handle for that service

---

<a id="ARCH-004"></a>

## ✅ Prefer Internal Feature Guards Over External Ifdefs

**Code should handle disabled features internally rather than requiring external
`#ifdef` guards.**

When a feature can be disabled, prefer making the factory/service return null or
no-op when disabled, rather than requiring callers to wrap every usage in
`#ifdef` guards. Scattered buildflags lead to missing deps and maintenance
burden.

**BAD:**

```cpp
// ❌ WRONG - external ifdef guards everywhere
#if BUILDFLAG(BRAVE_REWARDS_ENABLED)
  auto* rewards_service = RewardsServiceFactory::GetForProfile(profile);
  rewards_service->DoSomething();
#endif
```

**GOOD:**

```cpp
// ✅ CORRECT - factory handles disabled state internally
auto* rewards_service = RewardsServiceFactory::GetForProfile(profile);
if (rewards_service) {  // Returns null when disabled
  rewards_service->DoSomething();
}
```

---

<a id="ARCH-005"></a>

## ❌ Don't Misuse shared_ptr for Unowned Memory

**Don't use `shared_ptr` to take ownership of something you don't own.**

Using `shared_ptr` on memory owned by another class causes crashes when the
`shared_ptr` frees memory that is still referenced elsewhere.

**`std::shared_ptr` is banned in Chromium code outright** — there is no "strong
reason for shared ownership" exception (see
[CSM-005](coding-standards-memory.md#CSM-005) and the
[Chromium smart pointer guidelines](https://www.chromium.org/developers/smart-pointer-guidelines/)).
If you think you need shared ownership, rethink the design first; where it is
genuinely unavoidable, use `scoped_refptr<T>` with a `base::RefCounted` type —
but prefer redesign over reference counting (see
[CSM-032](coding-standards-memory.md#CSM-032)).

**BAD:**

```cpp
// ❌ WRONG - taking ownership of an unowned resource
void Init(network::ResourceRequest& request) {
  auto shared_request = std::make_shared<network::ResourceRequest>(request);
  // shared_request will free memory that may still be in use!
}
```

**GOOD:**

```cpp
// ✅ CORRECT - pass by reference or raw pointer for unowned resources
void Init(const network::ResourceRequest& request) {
  // Use the request directly, don't take ownership
}
```

---

<a id="ARCH-006"></a>

## Thread Safety - Service Method Calls

**Calling service methods from the wrong thread causes crashes.** Always verify
which thread a method expects to be called on. This is especially important for
ad-block and shields services.

---

<a id="ARCH-007"></a>

## ❌ Never Access Internal/Vendor Headers Directly

**Never use `#include "brave/vendor/..."` to access internal headers.** Internal
headers are not part of the public API and should not be accessed using full
paths to bypass visibility.

```cpp
// ❌ WRONG - accessing internal vendor headers directly
#include "brave/vendor/brave_base/random.h"

// ✅ CORRECT - use the public component API header
#include "brave/components/brave_rewards/core/engine/util/random_util.h"
```

---

<a id="ARCH-008"></a>

## ✅ Use Pref Change Registrar Instead of Custom Observers

**Use the existing `pref_change_registrar_` pattern for observing pref
changes.** Don't create custom observer interfaces when the pref change
registrar already handles this.

```cpp
// ❌ WRONG - custom observer for pref changes
class MyObserver : public PrefObserver {
  void OnPrefChanged(const std::string& pref_name) override;
};

// ✅ CORRECT - use pref change registrar
pref_change_registrar_.Add(
    prefs::kMyPref,
    base::BindRepeating(&MyClass::OnPrefChanged, base::Unretained(this)));
```

Also: check if the superclass already has a `pref_change_registrar_` before
adding a new one.

---

<a id="ARCH-009"></a>

## ❌ Don't Duplicate Pref Storage

**Don't cache pref values in member variables when you can just read the pref at
call time.**

```cpp
// ❌ WRONG - duplicating pref storage
bool is_opted_in_ = false;
void OnPrefChanged() { is_opted_in_ = prefs->GetBoolean(kOptedIn); }
bool IsOptedIn() { return is_opted_in_; }

// ✅ CORRECT - read pref when needed
bool IsOptedIn() { return prefs_->GetBoolean(kOptedIn); }
```

---

<a id="ARCH-010"></a>

## Factory Patterns

<a id="ARCH-011"></a>

### ✅ Use DependsOn for Factory Dependencies

**If your KeyedServiceFactory depends on other services, declare it with
`DependsOn`.** This ensures proper initialization order.

```cpp
MyServiceFactory::MyServiceFactory()
    : BrowserContextKeyedServiceFactory(...) {
  DependsOn(RewardsServiceFactory::GetInstance());
  DependsOn(AdsServiceFactory::GetInstance());
}
```

<a id="ARCH-012"></a>

### ✅ Return Null for Incognito Profiles

**If a service shouldn't be active in incognito, return null from
`GetForProfile` rather than overriding `GetBrowserContextToUse`.**

<a id="ARCH-013"></a>

### ❌ Components Don't Need Their Own Component Manager

**Each component does not need its own component manager.** Use a component
installer policy instead.

---

<a id="ARCH-014"></a>

## ✅ Use Abstract Base Classes to Avoid Layering Violations

**When browser-layer code needs to be accessed from components, create an
abstract base class in components and implement it in browser.**

```cpp
// ✅ In components/ - abstract interface
class BraveOmniboxClient {
 public:
  virtual bool IsAutocompleteEnabled() = 0;
};

// ✅ In browser/ - concrete implementation
class BraveOmniboxClientImpl : public BraveOmniboxClient {
  bool IsAutocompleteEnabled() override { ... }
};
```

Then cast to the abstract type in components without a layering violation.

---

<a id="ARCH-015"></a>

## ❌ Don't Initialize Services for Wrong Profile Types

**Never initialize services for profile types they shouldn't support.** For
example, never initialize Rewards service for incognito profiles. The
`GetBrowserContextToUse` method in factories must correctly return null for
unsupported profile types.

```cpp
// ❌ WRONG - returns the profile even for incognito
content::BrowserContext* GetBrowserContextToUse(
    content::BrowserContext* context) const override {
  return context;  // This creates services for incognito!
}

// ✅ CORRECT - return null for unsupported profiles
content::BrowserContext* GetBrowserContextToUse(
    content::BrowserContext* context) const override {
  if (context->IsOffTheRecord())
    return nullptr;
  return context;
}
```

---

<a id="ARCH-016"></a>

## ✅ Reuse Existing Services and Singletons

**Check for existing services and singletons before creating new ones.** Don't
create duplicate singletons for the same purpose (e.g., don't create a new
locale helper when `brave_ads::LocaleHelper` already exists).

**Use observers for decoupled notifications instead of adding direct
cross-service calls.**

---

<a id="ARCH-017"></a>

## ✅ Encapsulate Cleanup in the Owning Class

**Cleanup logic (like deleting files) should be encapsulated in the class that
owns the resource.** Don't spread cleanup code across multiple callers.

```cpp
// ❌ WRONG - caller handles cleanup details
tor_client_updater()->GetExecutablePath();
base::DeleteFile(path);

// ✅ CORRECT - owning class encapsulates cleanup
tor_client_updater()->Cleanup();
```

---

<a id="ARCH-018"></a>

## ✅ File Organization by Component

**Group files by component, not by platform.** For example,
`brave_rewards/android/` is preferred over `android/rewards/`.

```
# ❌ WRONG
brave/browser/android/rewards/brave_rewards_native_worker.cc

# ✅ CORRECT
brave/browser/brave_rewards/android/brave_rewards_native_worker.cc
```

This keeps related code together and is consistent with Chromium patterns like
`chrome/browser/history/android/`.

---

<a id="ARCH-019"></a>

## ✅ Exclude Entire Feature API from GN When Disabled

**When a feature is disabled via buildflag, exclude the entire API from the
build.** Don't leave API declarations with no implementation.

```gn
# ❌ WRONG - API always built, implementation conditionally empty
source_set("wallet_api") {
  sources = [ "wallet_api.cc" ]  # has empty stubs when disabled
}

# ✅ CORRECT - entire API excluded
if (brave_wallet_enabled) {
  source_set("wallet_api") {
    sources = [ "wallet_api.cc" ]
  }
}
```

---

<a id="ARCH-020"></a>

## ✅ Use Friend Class for Test/Private Access

**When tests or other classes need access to private members, use `friend`
declarations instead of making methods public or protected.** This rule is about
bypassing access control for convenience. **Under this rule, NEVER flag normal
inheritance where a subclass calls inherited protected methods or exposes new
public methods that delegate to them.**

**NEVER flag `*ForTesting()` methods under this rule.** They are an accepted
Chromium convention for exposing test-only accessors.

```cpp
// ❌ WRONG - making methods public just for testing
public:
  void InternalMethod();  // was private, made public for tests

// ✅ CORRECT - friend class
private:
  friend class BraveExternalProcessImporterBridge;
  void InternalMethod();
```

To add a friend declaration to an upstream class, use a `#define` in a
chromium_src header override that piggybacks the friend declaration onto an
existing method name:

```cpp
// chromium_src/chrome/browser/extensions/component_loader.h
#define AddNetworkSpeechSynthesisExtension    \
  AddNetworkSpeechSynthesisExtensionUnused(); \
  friend class BraveComponentLoader;          \
  void AddNetworkSpeechSynthesisExtension

#include <chrome/browser/extensions/component_loader.h>  // IWYU pragma: export
#undef AddNetworkSpeechSynthesisExtension
```

---

<a id="ARCH-021"></a>

## ✅ Callbacks for Queries, Observers for State Changes

**Observer methods should only be triggered by state changes
(Set/Create/Delete), never by query responses (Get/Fetch).** Use callbacks for
query responses.

```cpp
// ❌ WRONG - observer triggered by a query
void RewardsService::GetRecurringDonations() {
  ledger->GetRecurringDonations([this](auto list) {
    for (auto& observer : observers_)
      observer.OnRecurringDonationsList(list);  // Wrong!
  });
}

// ✅ CORRECT - callback for query
void RewardsService::GetRecurringDonations(GetDonationsCallback callback) {
  ledger->GetRecurringDonations(std::move(callback));
}

// ✅ CORRECT - observer for state change
void RewardsService::SetRecurringDonation(amount) {
  SaveToDB(amount);
  for (auto& observer : observers_)
    observer.OnRecurringDonationUpdated();
}
```

---

<a id="ARCH-022"></a>

## ❌ Don't Expose Internal Library Types in Public Headers

**Never expose internal implementation types in public component headers.** Use
the component's public API types (e.g., Mojo types) instead.

```cpp
// ❌ WRONG - internal database types in public rewards header
#include "brave/components/brave_rewards/core/engine/database/database_publisher_info.h"
void DoSomething(internal::database::DatabasePublisherInfo info);

// ✅ CORRECT - use public Mojo types
#include "brave/components/brave_rewards/core/mojom/rewards.mojom.h"
void DoSomething(mojom::PublisherInfoPtr info);
```

---

<a id="ARCH-023"></a>

## ✅ source_set Name Should Match Directory

**GN source_set names should match their directory name.** This makes paths
predictable and readable.

```gn
# ❌ WRONG
# In brave/components/brave_referrals/BUILD.gn
source_set("referrals") { ... }
# Referenced as //brave/components/brave_referrals:referrals

# ✅ CORRECT
source_set("browser") { ... }
# Referenced as //brave/components/brave_referrals/browser
```

---

<a id="ARCH-024"></a>

## ✅ Use `CHECK_IS_TEST` for Null Checks That Should Only Occur in Tests

**When a pointer should never be null in production but may be null in certain
test configurations, use `CHECK_IS_TEST()` before the null check.** This
documents that the null case is test-only and prevents confusion about whether
null is a valid production state.

```cpp
// ❌ WRONG - ambiguous null check
if (!g_brave_browser_process->speedreader_rewriter_service())
  return;

// ✅ CORRECT - explicit test-only guard
if (!service) {
  CHECK_IS_TEST();
  return;
}
```

---

<a id="ARCH-025"></a>

## ✅ Pass Dependencies via Constructors, Not Setter Callbacks

**When a service needs a dependency, pass it through the constructor rather than
using a separate `Set*Callback` method.** Constructor injection makes
dependencies explicit and avoids confusing initialization ordering.

```cpp
// ❌ WRONG - setting callback from an unrelated factory
void BraveVpnServiceFactory::BuildServiceInstanceFor(...) {
  auto* manager = BraveVPNConnectionManager::GetInstance();
  manager->SetInstallSystemServiceCallback(base::BindRepeating(...));
}

// ✅ CORRECT - pass dependency via constructor
BraveVPNConnectionManager::BraveVPNConnectionManager(
    base::RepeatingCallback<void()> install_callback)
    : install_system_service_callback_(std::move(install_callback)) {}
```

---

<a id="ARCH-026"></a>

## ✅ Use `ServiceIsNULLWhileTesting` for Optional Keyed Services

**When a `KeyedService` should not be created during unit tests that don't
provide the required dependencies, override `ServiceIsNULLWhileTesting()` to
return `true` in the factory.** This is cleaner than scattering null checks
throughout the codebase.

```cpp
// ❌ WRONG - null checks scattered everywhere
void MyService::DoSomething() {
  if (!local_state_) return;  // might be null in tests
}

// ✅ CORRECT - factory controls creation
bool MyServiceFactory::ServiceIsNULLWhileTesting() const {
  return true;
}
```

---

<a id="ARCH-027"></a>

## ❌ Never Call `GetOriginalProfile()` to Bypass Factory Checks

**Never call `GetOriginalProfile()` or similar methods to circumvent factory
profile checks.** If a factory returns null for a given profile type, that
profile is not supposed to use the service. Respect the factory's decision.

```cpp
// ❌ WRONG - circumventing factory profile checks
auto* profile = Profile::FromBrowserContext(context)->GetOriginalProfile();
auto* service = MyServiceFactory::GetForProfile(profile);

// ✅ CORRECT - respect what the factory returns
auto* service = MyServiceFactory::GetForProfile(
    Profile::FromBrowserContext(context));
if (!service)
  return;
```

---

<a id="ARCH-028"></a>

## ✅ Use `MaybeCreateForWebContents` for Conditional WebContents Helpers

**This applies only to helpers that must be attached to the `WebContents`
itself, because they also run on WebContents that are not tabs** (see
[ARCH-074](#ARCH-074)). Tab-scoped features belong in `BraveTabFeatures`
instead, where the same guards go in `BraveTabFeatures::Init()`.

**When such a helper should not be attached to all web contents (e.g., skipped
for incognito or when a feature is disabled), use a static
`MaybeCreateForWebContents` method** with the appropriate guards instead of
always creating and checking internally.

```cpp
// ❌ WRONG - always create, check internally
FooHelper::CreateForWebContents(web_contents);

// ✅ CORRECT - conditionally create with proper guards
static void MaybeCreateForWebContents(content::WebContents* web_contents) {
  auto* profile = Profile::FromBrowserContext(
      web_contents->GetBrowserContext());
  if (!profile->IsRegularProfile())
    return;
  if (!base::FeatureList::IsEnabled(kFoo))
    return;
  FooHelper::CreateForWebContents(web_contents);
}
```

---

<a id="ARCH-029"></a>

## ✅ Use `ProfileKeyedServiceFactory` for New Desktop Factories

**New keyed service factories on desktop should inherit from
`ProfileKeyedServiceFactory`** rather than the older
`BrowserContextKeyedServiceFactory`. See the Brave keyed services documentation.

---

<a id="ARCH-030"></a>

## ✅ Guard Significant or Experimental New Functionality Behind `base::Feature`

**Significant new features and experimental functionality should be guarded
behind a `base::Feature` flag** so they can be remotely disabled via Griffin if
issues arise. Use judgment -- not every change needs a feature flag. Feature
flags are most valuable for:

- Large or complex features with broad impact
- Experimental or risky functionality that may need to be rolled back
- Features where remote disabling provides a meaningful safety net

Small, self-contained changes and simple bug fixes typically do not need a
runtime feature flag.

```cpp
// ❌ WRONG - no feature guard, crash can't be remotely disabled
auto* service = MyNewServiceFactory::GetForProfile(profile);
service->DoSomething();  // Crashes if service unavailable

// ✅ CORRECT - guarded behind feature flag
if (!base::FeatureList::IsEnabled(features::kMyNewFeature))
  return;
auto* service = MyNewServiceFactory::GetForProfile(profile);
if (!service)
  return;
service->DoSomething();
```

---

<a id="ARCH-031"></a>

## ✅ Unify Platform-Specific Delegates

**When implementing functionality for both Android and desktop, unify the code
in a single delegate** rather than duplicating it across platforms. Extract only
the platform-specific parts (like tab handling) into the delegate interface.

```cpp
// ❌ WRONG - duplicated logic
class DesktopDelegate { /* same logic with BrowserList */ };
class AndroidDelegate { /* same logic with TabModel */ };

// ✅ CORRECT - unified logic, platform-specific tab access
class UnifiedDelegate {
  virtual std::vector<TabInfo> GetOpenTabs() = 0;  // platform-specific
  void DoSharedLogic() { /* uses GetOpenTabs() */ }  // shared
};
```

---

<a id="ARCH-032"></a>

## ❌ Don't Silently Fall Back on Unknown Types

**When handling unknown/unsupported types, prefer an explicit error rather than
silently falling back to a default.** Silent fallbacks mask bugs and make
debugging harder.

```cpp
// ❌ WRONG - silently treats unknown files as images
FileType GetFileType(const std::string& mime) {
  if (mime == "application/pdf") return FileType::kPDF;
  return FileType::kImage;  // Silent fallback!
}

// ✅ CORRECT - explicit error on unknown
std::optional<FileType> GetFileType(const std::string& mime) {
  if (mime == "application/pdf") return FileType::kPDF;
  if (mime.starts_with("image/")) return FileType::kImage;
  return std::nullopt;  // Caller handles unknown types
}
```

---

<a id="ARCH-033"></a>

## ✅ Separate Lifecycle Events from Data Change Events in Mojo

**A Mojo `Changed` event should only fire when actual data changes occur.**
Don't conflate lifecycle events (model loading, listener registration) with data
mutation events. Provide separate events.

```cpp
// ❌ WRONG - Changed fires on initialization, not actual change
interface BookmarksListener {
  Changed(BookmarksChange change);  // Fires on model load AND data change
};

// ✅ CORRECT - separate lifecycle and data events
interface BookmarksListener {
  OnBookmarksReady();                // Fires once when model is loaded
  OnBookmarksChanged(BookmarksChange change);  // Only fires on actual changes
};
```

---

<a id="ARCH-034"></a>

## ✅ Use `base::BarrierCallback` for Parallel Async Aggregation

**Use `base::BarrierCallback` to aggregate results from multiple parallel async
operations** rather than manually tracking completion counts. This simplifies
multi-callback aggregation.

```cpp
// ❌ WRONG - manual tracking
int pending_count_ = 3;
std::vector<Result> results_;
void OnResult(Result r) {
  results_.push_back(std::move(r));
  if (--pending_count_ == 0) OnAllComplete();
}

// ✅ CORRECT - barrier callback
auto barrier = base::BarrierCallback<Result>(
    3, base::BindOnce(&MyClass::OnAllComplete, weak_factory_.GetWeakPtr()));
service1->Fetch(barrier);
service2->Fetch(barrier);
service3->Fetch(barrier);
```

---

<a id="ARCH-035"></a>

## ❌ Mojom Enums Must Be Top-Level When Targeting iOS

**Mojom enums cannot be nested inside mojom structs when the target includes
iOS.** The Objective-C++ code generator produces invalid code for nested enums
(`common.mojom.objc.mm` build failure). Always define mojom enums at the top
level of the `.mojom` file.

```mojom
// ❌ WRONG - nested enum breaks iOS build
struct ModelConfig {
  enum Category {
    kChat = 0,
    kCompletion = 1,
  };
  Category category;
};

// ✅ CORRECT - top-level enum
enum ModelCategory {
  kChat = 0,
  kCompletion = 1,
};

struct ModelConfig {
  ModelCategory category;
};
```

---

<a id="ARCH-036"></a>

## ❌ No Content-Layer Dependencies for iOS-Targeted Components

**Components that must build for iOS (like `brave_wallet`) cannot depend on
content-layer types** (`content::WebContents`, `content::BrowserContext`). iOS
uses WebKit, not Chromium's content layer. Pass specific dependencies
(`PrefService*`, `URLLoaderFactory`) instead.

---

<a id="ARCH-037"></a>

## ✅ Use Layered Component Structure (`core/` + `content/`)

**When a component needs to work on both iOS and content-based platforms, use a
layered component structure.** Split the component into `core/` (iOS-compatible,
no `//content` dependency) and `content/` (uses `//content` APIs). This follows
the Chromium componentization cookbook pattern.

```
components/brave_shields/
├── core/           # iOS-compatible code, no //content deps
│   ├── browser/    # Browser-process logic (no content types)
│   ├── common/     # Shared across processes
│   └── test/
└── content/        # Content-layer integration (WebContents, etc.)
    ├── browser/    # Browser-process code using content types
    └── test/
```

**Rules:**

- `core/` must never depend on `//content` or `content/` subdirectories
- `content/` may depend on `core/` and `//content`
- `ios/` contains iOS-specific code. It generally drives shared `core/` code,
  serving the same role as `content/` on content-based platforms. It may depend
  on `core/`, but MUST NOT depend on `//content` or the component's `content/`
  directory.
- iOS builds pull in `core/` and any `ios/` integration, NEVER `content/`
- Business logic belongs in `core/`; content-layer glue belongs in `content/`
- At the component root, use layer directories (`core/`, `content/`, `ios/`) or
  process directories (`browser/`, `renderer/`, `common/`), NEVER both. When
  introducing layers, move existing process directories into the appropriate
  layer. Create only the layer and process directories the component needs; not
  all of them are required.

```text
# ❌ WRONG - layer and process directories at the same level
components/example/
├── core/
├── content/
├── ios/
├── browser/
└── common/

# ✅ CORRECT - process directories at the component root
components/example/
├── browser/
├── renderer/
└── common/

# ✅ CORRECT - layer directories at the root, process directories within layers
components/example/
├── core/
│   ├── browser/
│   └── common/
├── content/
│   ├── browser/
│   └── renderer/
└── ios/
```

---

<a id="ARCH-038"></a>

## ❌ No Circular Dependencies Between Components

**Component dependencies must form a strictly tree-shaped graph — no circular
dependencies.** If component A depends on component B, then B must never depend
on A (directly or transitively). Use delegate interfaces or observers to break
cycles.

---

<a id="ARCH-039"></a>

## ✅ Service/Decoder Code Belongs in `services/` Not `components/.../browser/`

**Mojo service implementations and data decoders should live in a `services/`
directory**, not inside `components/.../browser/`. This follows Chromium
conventions and keeps service code at the correct architectural layer.

---

<a id="ARCH-040"></a>

## ❌ Utility Process Code Must Not Depend on Browser Process Code

**Code that runs in the utility process must never depend on browser process
code.** Any code shared between the browser process and the utility process must
live in a `common/` directory, not a `browser/` directory.

This is a multi-process architecture boundary. The utility process (where
sandboxed services run) is a separate process from the browser process, and
dependency direction must be respected:

- `components/.../browser/` — browser process only
- `components/.../common/` — shared between processes (browser, utility,
  renderer)
- `components/services/...` — utility process service implementations

```
# ❌ WRONG - utility process service depending on browser/ code
# In components/services/brave_shields/BUILD.gn
deps = [
  "//brave/components/brave_shields/core/browser/adblock",  # Browser-only!
]

# ✅ CORRECT - shared code moved to common/
# In components/services/brave_shields/BUILD.gn
deps = [
  "//brave/components/brave_shields/core/common/adblock",  # Shared!
]
```

When code needs to be used by both processes, move it from `browser/` to
`common/`.

---

<a id="ARCH-041"></a>

## ✅ Prefer Static Singleton Over KeyedService When No Profile Dependency

**When a service has no per-profile state and doesn't depend on profile-specific
data, use a static singleton with `base::NoDestructor` instead of a
`KeyedService`.** KeyedService adds unnecessary complexity when there's no
profile dependency.

```cpp
// ❌ WRONG - KeyedService for profile-independent data
class ModelListServiceFactory : public BrowserContextKeyedServiceFactory { ... };

// ✅ CORRECT - static singleton
class ModelListService {
 public:
  static ModelListService& GetInstance() {
    static base::NoDestructor<ModelListService> instance;
    return *instance;
  }
};
```

---

<a id="ARCH-042"></a>

## ✅ Flag Destructive Pref Operations for UX Review

**Operations that delete user data (clearing preferences, wiping storage) must
be flagged for UX review before implementation.** Silent data deletion is a poor
user experience and may violate user expectations.

---

<a id="ARCH-043"></a>

## ✅ Use Pre-Allocated Vectors for Ordered Async Results

**When aggregating results from multiple parallel async calls that must maintain
order, pre-allocate a vector and insert results by index** rather than using a
map and sorting later.

```cpp
// ❌ WRONG - map loses original order
std::map<int, Result> results_by_index_;

// ✅ CORRECT - pre-allocated vector with indexed insertion
std::vector<Result> results_(num_requests);
// In each callback:
results_[request_index] = std::move(result);
```

---

<a id="ARCH-044"></a>

## ✅ Use Existing Mojom Types Instead of Duplicating in C++

**When mojom types already describe the data shape, use them directly in C++
instead of creating redundant C++ struct types.** Duplicating types creates a
synchronization burden and increases the risk of the two definitions drifting
apart.

```cpp
// ❌ WRONG - redundant C++ struct
struct ToolConfig {
  std::string name;
  std::string description;
};

// ✅ CORRECT - use the mojom type directly
// mojom::ToolConfig already has name and description fields
void RegisterTool(mojom::ToolConfigPtr config);
```

---

<a id="ARCH-045"></a>

## ❌ Don't Expose Cache Keys in API Interfaces

**Internal cache keys should not leak into public API interfaces.**
Auto-generate unique cache keys internally rather than requiring callers to
provide or manage them.

```cpp
// ❌ WRONG - caller must know about cache keys
void FetchData(const std::string& url, const std::string& cache_key,
               Callback cb);

// ✅ CORRECT - cache key generated internally
void FetchData(const std::string& url, Callback cb);
// Internally: cache_key = GenerateKey(url, params)
```

---

<a id="ARCH-046"></a>

## ✅ Reorder Data for UI Presentation on Client Side

**Data reordering for UI presentation (sorting, grouping, prioritizing) belongs
in the client/UI layer, not in the core data layer or API response.** The
backend should return data in its canonical order; the frontend transforms it
for display.

---

<a id="ARCH-047"></a>

## ✅ Mojom Interface Naming Should Be UI-Framework Agnostic

**When defining Mojom interfaces that could be consumed by different UI
frameworks (WebUI, native iOS, etc.), avoid framework-specific naming like
"PageHandler".** Use more neutral naming like "UIHandler" to remain consistent
and not imply a web-only interface.

```mojom
// ❌ WRONG - implies web-only
interface HistoryPageHandler { ... };

// ✅ CORRECT - framework-agnostic
interface HistoryUIHandler { ... };
```

---

<a id="ARCH-048"></a>

## ✅ Use Mojo Interfaces for Trusted/Untrusted WebUI Communication

**When communicating between trusted and untrusted WebUI frames, use a mojo
interface rather than `postMessage`.** The Chromium documentation advises
against `postMessage` across trust boundaries. Only avoid mojo when the frame
intentionally executes untrusted code and reducing API surface is a deliberate
security choice.

---

<a id="ARCH-049"></a>

## ✅ Gate UI Restrictions at UI Layer, Not in Core Utility Functions

**UI-specific restrictions should be gated at the UI layer, not in core utility
functions.** Coupling core logic (like `IsFeatureEnabled()`) to UI state (like
WebUI availability) creates unexpected test failures and tight coupling.

```cpp
// ❌ WRONG - core utility coupled to UI state
bool IsZCashShieldedTransactionsEnabled() {
  return IsZCashEnabled() && kShieldedEnabled.Get() && IsWalletWebUIEnabled();
  //                                                   ^^^^^^^^^^^^^^^^^ UI concern!
}

// ✅ CORRECT - gate at UI layer
bool IsZCashShieldedTransactionsEnabled() {
  return IsZCashEnabled() && kShieldedEnabled.Get();
}
// UI layer checks: if (!IsWalletWebUIEnabled()) { hide shielded tx UI }
```

---

<a id="ARCH-050"></a>

## ✅ Policy-Disabled Features: Hide UI Entirely

**When a feature is disabled by admin policy with ENFORCED enforcement, hide the
UI entirely** rather than just disabling/greying out controls. For RECOMMENDED
policies, the UI should still be visible since the user can override. On macOS,
`defaults write` creates RECOMMENDED level policies, not MANDATORY.

```cpp
// ❌ WRONG - just disabling controls
if (IsFeatureManaged()) {
  button->SetEnabled(false);  // greyed out but visible
}

// ✅ CORRECT - hide entirely for enforced, visible for recommended
if (IsFeatureManaged() &&
    enforcement == Enforcement::kEnforced) {
  section->SetVisible(false);  // completely hidden
}
```

---

<a id="ARCH-051"></a>

## ✅ Check Value Changed Before Firing State Notifications

**Before calling observer notification methods, check if the value actually
changed.** Store the old value, update, then compare. This avoids unnecessary
observer notifications and potential re-renders.

```cpp
// ❌ WRONG - always notifies even when value unchanged
visual_content_used_percentage_ = new_value;
OnStateForConversationEntriesChanged();

// ✅ CORRECT - only notify on actual change
auto old_value = visual_content_used_percentage_;
visual_content_used_percentage_ = new_value;
if (old_value != visual_content_used_percentage_) {
  OnStateForConversationEntriesChanged();
}
```

---

<a id="ARCH-053"></a>

## ❌ Avoid Cross-Feature Module Dependencies

**Feature modules should not import classes from other unrelated feature
modules.** For example, a VPN feature should not directly depend on classes from
the Rewards or Wallet modules. If shared functionality is needed, extract it
into a common utility or use an interface/abstraction layer. Cross-feature
dependencies create tight coupling that makes features hard to modify or remove
independently.

---

<a id="ARCH-054"></a>

## ✅ Shared URL Constants Belong in `components/brave_domains`

**When a URL constant or URL-building function (like a service endpoint) is
shared across multiple components with no clear single owner, place it in the
`//brave/components/brave_domains:urls` target.** Don't duplicate it in each
component, and don't add it to the legacy `brave_constants.h`. For
environment-aware URLs, use `GetServicesDomain()` from
`brave/components/brave_domains/service_domains.h`.

```cpp
// ❌ WRONG - duplicated across components
// components/brave_rewards/common/constants.h
inline constexpr char kGate3Url[] = "https://gate3.brave.com";
// components/brave_wallet/common/constants.h
inline constexpr char kGate3Url[] = "https://gate3.brave.com";

// ✅ CORRECT - shared via brave/components/brave_domains/urls.h
GURL GetGate3URL();  // environment-aware, uses GetServicesDomain()
```

---

<a id="ARCH-055"></a>

## ✅ Prefer Non-Optional Arrays Over Optional Arrays in Mojom

**In Mojom interface definitions, prefer a non-optional array (empty for "no
items") over an optional array (`array<Type>?`).** Only use optional arrays when
`null` has a distinct semantic meaning from "empty."

```mojom
// ❌ AVOID - unless null means something different from empty
struct SearchResult {
  array<string>? queries;  // Is null different from []?
};

// ✅ PREFERRED - empty array means "no items"
struct SearchResult {
  array<string> queries;  // Empty array = no queries
};
```

---

<a id="ARCH-056"></a>

## ❌ Don't Add New Code to `components/l10n/`

**The `components/l10n/` directory is deprecated.** Use Chromium's built-in
localization functionality instead. Do not add new files or classes to this
directory. If no Chromium equivalent exists for your use case, discuss
alternatives before resorting to `components/l10n/`.

---

<a id="ARCH-057"></a>

## ✅ Match Feature Scope to the Correct Ownership Primitive

**Every feature must be scoped to exactly one of four ownership primitives: Tab,
Browser Window, Profile, or Global.** Choose the narrowest scope that fits the
feature's data and lifetime requirements. See
[Chromium Browser Design Principles](https://chromium.googlesource.com/chromium/src/+/main/docs/chrome_browser_design_principles.md).

| Scope              | Owner                               | Examples                                  |
| ------------------ | ----------------------------------- | ----------------------------------------- |
| **Tab**            | `TabFeatures` (`BraveTabFeatures`)  | Find-in-page, print preview, page actions |
| **Browser Window** | `BrowserWindowFeatures`             | Omnibox, bookmarks bar, vertical tabs     |
| **Profile**        | `BrowserContextKeyedServiceFactory` | Rewards, Wallet, sync services            |
| **Global**         | `GlobalFeatures`                    | Process-wide features spanning profiles   |

**Rules:**

- Tab-scoped features must not store browser-window state (tabs can move between
  windows)
- Browser-window-scoped features must not store profile state (multiple windows
  can share a profile)
- Profile-scoped features use `KeyedServiceFactory` with proper `DependsOn`
  declarations
- Global features are rare; most features should be profile-scoped or narrower

**Within a tab, scope data to the object whose lifetime matches it.** The tab
itself is the `TabInterface`, which sits above the `WebContents`. On desktop, a
tab can outlive its `WebContents`: discarding the tab replaces the `WebContents`
(see [ARCH-075](#ARCH-075)), so tab-wide state stored in `WebContentsUserData`
is lost while a tab feature owned through the `TabInterface` keeps it. A
`WebContents` in turn typically outlives the `Page` and `RenderFrameHost` of
each document it has replaced and each `NavigationHandle` that has finished.
Storing per-navigation, per-page, or per-document state on the tab or the
`WebContents` (in a tab feature member or `WebContentsUserData`) lets it outlive
the navigation it describes. A later navigation, a page restored from the
back/forward cache, or an activated prerender then sees state that belongs to a
different page. Less often, concurrent navigations or subframes overwrite each
other's state.

A `WebContents` also doesn't outlive everything it starts. A `NavigationHandle`
still in flight when the `WebContents` is destroyed ends without committing, and
keepalive requests such as `fetchLater()` and `navigator.sendBeacon()` can be
sent after their document and `WebContents` are gone. Code that handles them
must not assume the `WebContents` or its user data still exists.

| Data describes                           | Attach to                                                                    | Cleared when                                                        |
| ---------------------------------------- | ---------------------------------------------------------------------------- | ------------------------------------------------------------------- |
| The tab, across navigations and discards | `TabInterface` (a `BraveTabFeatures` member)                                 | The tab is closed                                                   |
| The tab's current `WebContents`          | `WebContents` (`WebContentsUserData`, created in `BraveTabFeatures::Init()`) | The `WebContents` is destroyed, including when the tab is discarded |
| One in-progress navigation               | `NavigationHandle` (`NavigationHandleUserData`)                              | The navigation finishes                                             |
| One session history entry                | `NavigationEntry` (`SetUserData`)                                            | The entry is removed                                                |
| The main-frame page                      | `Page` (`PageUserData`)                                                      | The page is destroyed (kept while in back/forward cache)            |
| One document in any frame                | `RenderFrameHost` (`DocumentUserData`, or `DocumentService`)                 | The frame navigates to a new document or is destroyed               |

```cpp
// ❌ WRONG - per-page state on the WebContents survives later navigations
void MyTabHelper::DidFinishNavigation(content::NavigationHandle* handle) {
  if (ShouldBlock(handle->GetURL())) {
    page_blocked_ = true;  // still true after navigating to another page
  }
}

// ✅ CORRECT - state is destroyed with the page it describes
void MyTabHelper::DidFinishNavigation(content::NavigationHandle* handle) {
  if (ShouldBlock(handle->GetURL())) {
    MyPageData::CreateForPage(handle->GetRenderFrameHost()->GetPage());
  }
}
```

<a id="ARCH-066"></a>

## ✅ Swap-and-Process for Reentrancy Protection

**When processing a queue of pending callbacks or items, swap the queue into a
local variable before iterating.** This protects against reentrancy — if
processing an item triggers code that adds new items to the queue, those new
items won't be processed in the current iteration and won't cause infinite
loops.

```cpp
// ❌ WRONG - reentrancy can corrupt the iteration
for (auto& callback : pending_callbacks_) {
  std::move(callback).Run();  // might add to pending_callbacks_!
}
pending_callbacks_.clear();

// ✅ CORRECT - swap-and-process
auto callbacks = std::exchange(pending_callbacks_, {});
for (auto& callback : callbacks) {
  std::move(callback).Run();  // safe, iterating local copy
}
```

---

<a id="ARCH-058"></a>

## ❌ Don't Store Window-Scoped State on Tab-Scoped Objects

**Tab-scoped features must never hold references to browser-window-level
objects.** Tabs can move between browser windows (drag-and-drop, "move to new
window"), so storing a `Browser*` or `BrowserWindowInterface*` on a tab feature
causes use-after-free or stale-reference bugs.

````cpp
// ❌ WRONG - tab feature holding a browser pointer
class FooTabFeature {
  raw_ptr<Browser> browser_;  // Stale when tab moves to another window!
};

// ✅ CORRECT - tab feature holds only tab-scoped dependencies
class FooTabFeature {
  raw_ref<tabs::TabInterface> tab_;
  // To access the current window: tab_->GetBrowserWindowInterface()
};

<a id="ARCH-067"></a>

## ✅ Guard `base::BarrierCallback` Against Zero Count

**`base::BarrierCallback` with zero invocations will never call its done callback.** Always check for the zero case before constructing a `BarrierCallback`, or handle it with an early return.

```cpp
// ❌ WRONG - done_callback never fires if items is empty
auto barrier = base::BarrierCallback<Result>(items.size(), done_callback);
for (const auto& item : items) {
  FetchAsync(item, barrier);
}

// ✅ CORRECT - handle empty case
if (items.empty()) {
  std::move(done_callback).Run({});
  return;
}
auto barrier = base::BarrierCallback<Result>(items.size(), std::move(done_callback));
````

---

<a id="ARCH-059"></a>

## ❌ Avoid Lazy Instantiation of Features

**Features should be eagerly created with explicit lifetime management, not
lazily instantiated on first use.** Lazy instantiation causes inconsistent
initialization order between production and tests, making bugs hard to
reproduce.

```cpp
// ❌ WRONG - lazy instantiation
MyService* MyServiceFactory::GetForProfile(Profile* profile) {
  // Created on first call; tests may never call this
  return static_cast<MyService*>(
      GetInstance()->GetServiceForBrowserContext(profile, /*create=*/true));
}

// ✅ CORRECT - eager creation via ServiceIsCreatedWithBrowserContext
class MyServiceFactory : public ProfileKeyedServiceFactory {
  bool ServiceIsCreatedWithBrowserContext() const override {
    return true;  // Created when profile is created
  }
};
```

For tab/window features, create them in `BraveTabFeatures::Init()` (see
[ARCH-074](#ARCH-074)) or `BrowserWindowFeatures::Init()` respectively.

<a id="ARCH-068"></a>

## ✅ New P3A Metrics Require Privacy Review

**When adding new p3a (privacy-preserving analytics) metrics, post a brief
description of the new metrics in the p3a Slack channel for privacy review
before merging.** P3A metrics have strict privacy requirements and must be
reviewed by the analytics team.

---

<a id="ARCH-060"></a>

## ✅ Callback Execution Must Be Consistently Sync or Async

**For a given callback, execution must be either always synchronous or always
asynchronous — never sometimes one and sometimes the other.** Mixed sync/async
execution creates subtle bugs because callers cannot reason about when their
callback will run.

```cpp
// ❌ WRONG - sometimes sync, sometimes async
void FetchData(Callback cb) {
  if (cache_.contains(key)) {
    cb.Run(cache_[key]);  // Sync!
  } else {
    network_->Fetch(key, std::move(cb));  // Async!
  }
}

// ✅ CORRECT - always async
void FetchData(Callback cb) {
  if (cache_.contains(key)) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(cb), cache_[key]));
  } else {
    network_->Fetch(key, std::move(cb));
  }
}
```

---

<a id="ARCH-061"></a>

## ❌ Avoid Re-entrancy; Localize Control Flow

**Control flow should remain as localized as possible.** Pass all relevant state
as parameters rather than querying non-local state mid-execution. Re-entrant
code (where a callback triggers another call back into the same object) is
error-prone and hard to reason about.

```cpp
// ❌ WRONG - querying non-local state mid-operation
void ProcessItem(int id) {
  auto item = global_registry_->GetItem(id);  // Non-local state
  auto config = settings_manager_->GetConfig();  // More non-local state
  DoWork(item, config);
}

// ✅ CORRECT - all state passed as parameters
void ProcessItem(const Item& item, const Config& config) {
  DoWork(item, config);
}
```

If re-entrancy is unavoidable, document it clearly and use guards (e.g.,
`base::AutoReset`) to prevent infinite recursion.

---

<a id="ARCH-062"></a>

## ✅ Every UI Feature Needs a CUJ Test

**Every feature that adds or modifies user-visible UI should have at least one
Critical User Journey (CUJ) test** using `InteractiveBrowserTest`. Do not use
`BrowserWithTestWindowTest` — it forces `if (!browser_view)` test-only checks in
production code. Use browser tests or unit tests with proper dependency
injection instead.

This rule applies to features with UI changes (new views, buttons, dialogs,
etc.). Non-UI components such as tab helpers, services, or background logic
should be covered by unit tests or browser tests appropriate to the code.
**NEVER require a CUJ test when there is no user-visible interaction to
validate.**

**Exception:** This rule targets native (Views) UI that `InteractiveBrowserTest`
can drive. **NEVER require a CUJ test for WebUI pages such as `brave://settings`
or `chrome://history`, where `InteractiveBrowserTest`-style testing is not
available, nor for trivial UI with no meaningful logic to test (e.g. a toggle
wired to a pref), nor for changes that follow an existing untested pattern in
the surrounding code.**

```cpp
// ✅ CORRECT - CUJ test: validates user-visible behavior end-to-end
IN_PROC_BROWSER_TEST_F(MyFeatureInteractiveTest, UserCanToggleFeature) {
  RunTestSequence(
      PressButton(kMyButton),
      WaitForShow(kResultView),
      CheckViewProperty(kResultView, &views::Label::GetText, u"Enabled"));
}
```

---

<a id="ARCH-062b"></a>

## ❌ Avoid Change Detector Tests

**Avoid change detector tests.** A change detector test is easy to spot because
the test logic mirrors the production logic — it just calls the same method and
checks the obvious result. These tests break whenever the implementation changes
but catch no real bugs. The purpose of a unit test is to validate behavior
across common and edge cases for code that has many possible valid inputs.

```cpp
// ❌ WRONG - change detector test: test logic mirrors production logic
class ShowButtonOnBrowserActivation : public BrowserActivationListener {
  void ShowButton();
  bool DidShowButton();
  void BrowserDidActivate() override { ShowButton(); }
};

TEST(ShowButtonOnBrowserActivationTest, ShowButtonOnActivate) {
  ShowButtonOnBrowserActivation listener;
  listener.BrowserDidActivate();          // Just calls the method...
  EXPECT_TRUE(listener.DidShowButton());  // ...and checks the obvious result
}

// ❌ WRONG - change detector test: verifying structure, not behavior
TEST_F(MyFeatureTest, ButtonExists) {
  EXPECT_NE(nullptr, view->GetButtonByID(kMyButton));
}
```

```cpp
// ✅ CORRECT - unit test: validates behavior across common and edge cases
bool IsPrime(int input);
TEST(Math, CheckIsPrime) {
  EXPECT_TRUE(IsPrime(2));
  EXPECT_TRUE(IsPrime(3));
  EXPECT_FALSE(IsPrime(99));
  EXPECT_FALSE(IsPrime(-2));
}
```

---

<a id="ARCH-063"></a>

## ❌ Avoid Global Functions That Access Non-Global State

**Global functions (free functions, static methods) should not access non-global
state.** If a function needs profile-specific or window-specific data, it should
receive that data as a parameter rather than reaching into global registries.

```cpp
// ❌ WRONG - global function reaching into non-global state
bool IsFeatureReady() {
  auto* profile = ProfileManager::GetLastUsedProfile();
  return MyServiceFactory::GetForProfile(profile)->IsReady();
}

// ✅ CORRECT - caller provides the dependency
bool IsFeatureReady(MyService* service) {
  return service->IsReady();
}
```

---

<a id="ARCH-064"></a>

## ✅ Use Unowned User Data Pattern for Tab/Window Feature Retrieval When External Retrieval Is Needed

Tab-scoped and browser-window-scoped features use one of two ownership patterns
depending on whether external code needs to retrieve them. See the upstream
[Chrome Browser Design Principles](https://chromium.googlesource.com/chromium/src/+/main/docs/chrome_browser_design_principles.md#architecture)
for background.

**Simple `unique_ptr` member** — Use when the feature is **self-contained**
(observes events internally, doesn't need to be looked up by other code). Owned
as a `unique_ptr` member of `BraveTabFeatures` / `BraveBrowserWindowFeatures`.
Upstream example: `JsOptimizationsPageActionController` takes its dependencies
in the constructor and is simply instantiated in `TabFeatures::Init()`:

```cpp
// In BraveTabFeatures:
std::unique_ptr<MyTabFeature> my_tab_feature_;
```

**Unowned User Data pattern** — Use when **external code needs to retrieve** the
feature from a `TabInterface` or `BrowserWindowInterface` via a static `From()`
method. This separates creation/lifetime management from retrieval. Upstream
example: `CommerceUiTabHelper` is retrieved externally via
`CommerceUiTabHelper::From(tab)` by UI code that needs to query commerce state
for a given tab. See
[Unowned User Data README](https://chromium.googlesource.com/chromium/src/+/main/ui/base/unowned_user_data/README.md).

Example of external retrieval that motivates this pattern:

```cpp
// Code outside the feature (e.g. a toolbar button or bubble) needs to
// look up the feature for a given tab:
auto* feature = MyTabFeature::From(tab);
if (feature) {
  feature->DoSomething();
}
```

**Setup (~7 lines of boilerplate):**

```cpp
// In header:
class MyTabFeature {
 public:
  DECLARE_USER_DATA(MyTabFeature)

  explicit MyTabFeature(tabs::TabInterface& tab, /* other deps */);

  // Returns null when `tab` is null.
  static MyTabFeature* From(tabs::TabInterface* tab);

 private:
  ui::ScopedUnownedUserData<MyTabFeature> scoped_unowned_user_data_;
};

// In .cc:
DEFINE_USER_DATA(MyTabFeature)

// static
MyTabFeature* MyTabFeature::From(tabs::TabInterface* tab) {
  return tab ? Get(tab->GetUnownedUserDataHost()) : nullptr;
}

MyTabFeature::MyTabFeature(tabs::TabInterface& tab, /* other deps */)
    : scoped_unowned_user_data_(tab.GetUnownedUserDataHost(), *this) {}
```

**Creation in TabFeatures::Init() or BrowserWindowFeatures::Init():**

```cpp
// Desktop: using the factory lets tests override the feature.
my_tab_feature_ = GetUserDataFactory().CreateInstance<MyTabFeature>(
    tab,        // For the injection function
    tab, ...    // Normal constructor args
);
```

On Android, `TabFeatures::GetUserDataFactory()` is private to upstream, so
`BraveTabFeatures` creates the feature with `std::make_unique`.

**Production retrieval:**

```cpp
auto* feature = MyTabFeature::From(tab);

// From a WebContents, which may not be a tab's:
auto* feature =
    MyTabFeature::From(tabs::TabInterface::MaybeGetFromContents(web_contents));
```

Look the feature up with `From()` at each point of use rather than caching a
pointer or `WeakPtr` to it. Tab features are destroyed when the tab is closed,
before the tab strip notifies its observers and before the contents is
destroyed, and a discarded contents is no longer mapped to its tab, so `From()`
returns null once the feature is gone.

---

<a id="ARCH-065"></a>

## ✅ Use Factory Overrides for Integration Testing of Unowned User Data Features

**For integration tests that need mock features in a live browser, use
`GetUserDataFactoryForTesting().AddOverrideForTesting()`** to substitute a mock
before browser initialization. For unit tests, construct the feature against a
`tabs::MockTabInterface`.

**Unit test — attach to mock interface:**

```cpp
// MockTabInterface is already a NiceMock and returns its own
// UnownedUserDataHost, so neither needs setting up.
tabs::MockTabInterface mock_tab_;

// Feature attaches itself via ScopedUnownedUserData in constructor
my_feature_.emplace(mock_tab_, ...);
ASSERT_EQ(MyTabFeature::From(&mock_tab_), &*my_feature_);
```

**Integration test — factory override for live browser (desktop only):**

```cpp
// Install override BEFORE browser creation
auto override = tabs::TabFeatures::GetUserDataFactoryForTesting()
    .AddOverrideForTesting(
        base::BindRepeating([](tabs::TabInterface& tab) {
          return std::make_unique<MyTabFeatureMock>(tab);
        }));
```

This avoids `BrowserWithTestWindowTest` (which Chromium discourages for
production features) and enables testing with real browser infrastructure.

<a id="ARCH-069"></a>

## ✅ Preference Keys Must Be Correct Before Shipping

**Preference keys that get persisted to disk must be spelled correctly before
the first release that includes them.** Changing a preference key after it ships
requires a migration path to avoid losing user data. Double-check key strings
during review.

---

<a id="ARCH-070"></a>

## ✅ Keep PRs Focused on a Single Purpose

**Each pull request should have one main purpose. Avoid bundling unrelated
"ride-along" changes into the same PR.** If you notice something unrelated that
needs fixing while working on a PR, make that fix in a separate PR instead.

Focused PRs are easier to review, easier to revert if something goes wrong, and
produce a cleaner git history. Mixing unrelated changes obscures the intent of
each change and makes bisecting regressions harder.

Small, closely related cleanups in code you are already modifying are
acceptable. Formatting changes required by the formatter or presubmit are also
fine but should be in a separate commit within the same PR.

Examples of ride-along changes to avoid:

- Fixing a separate bug you noticed while implementing a feature
- Adding unrelated refactoring alongside a behavioral change
- Large-scale renaming or reformatting unrelated to your change
- Reordering functions or methods for aesthetic reasons

---

<a id="ARCH-071"></a>

## ❌ No Browser-Process-Only APIs in `common/` Directories

**Code under `components/.../common/` must not depend on APIs that only exist in
the browser process** — `PrefService`, `content::BrowserContext`, `Profile`,
`g_browser_process`, etc. `common/` is compiled into any process that links the
component (browser, renderer, utility), so referencing browser-only types there
is meaningless or unsafe for non-browser callers.

This is the inverse of the `common/` rule above: code moves _into_ `common/`
only when it is genuinely safe for every process.

```cpp
// ❌ WRONG - common/ helper that takes a PrefService
// components/playlist/core/common/utils.h
namespace playlist {
bool IsPlaylistEnabled(PrefService* prefs);  // PrefService is browser-only!
}
```

```
# ❌ WRONG - common/DEPS opening access to browser-only deps
# components/playlist/core/common/DEPS
include_rules = [
  "+components/prefs",
]
```

```cpp
// ✅ CORRECT - helper lives in browser/, where PrefService is valid
// components/playlist/core/browser/utils.h
namespace playlist {
bool IsPlaylistEnabled(PrefService* prefs);
}
```

**Directory rules:**

- `common/` — deps must be safe for every process: `//base`, mojom, shared
  structs
- `browser/` — browser process only; `PrefService`, `BrowserContext`, `Profile`,
  `g_browser_process`
- `renderer/` — renderer process only
- `services/` — utility process services

A new `+components/prefs` line (or similar) in a `common/DEPS` file is almost
always a sign that the helper belongs in `browser/` instead.

---

<a id="ARCH-072"></a>

## ✅ Factory Return Value Must Be Stable Across the Browser Session

**A `KeyedServiceFactory` may only return `nullptr` (or skip service creation)
based on attributes that are fixed for the entire browser session** — profile
type, buildflags, and feature flags. Do not gate the result on user-modifiable
prefs.

This rule applies to both places a factory can return null:

1. `BuildServiceInstanceForBrowserContext` (returning `nullptr` skips creation),
   and
2. The static `GetForProfile` / `GetForBrowserContext` accessor (returning
   `nullptr` before delegating to the base class).

If the null-vs-non-null result depends on a pref that can change at runtime, the
service will be present or absent for the rest of the session regardless of
subsequent toggles, forcing a browser restart to apply the user's choice.
Callers also start to defensively null-check what should be a stable handle.

```cpp
// ❌ WRONG - factory result depends on a runtime-toggleable pref
std::unique_ptr<KeyedService>
BraveWalletServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  PrefService* prefs = user_prefs::UserPrefs::Get(context);
  if (!prefs->GetBoolean(kBraveWalletEnabledPref)) {
    return nullptr;  // User toggling the pref now requires a restart
  }
  return std::make_unique<BraveWalletService>(...);
}

// ❌ ALSO WRONG - same anti-pattern, just moved into the accessor
// static
BraveWalletService* BraveWalletServiceFactory::GetForProfile(Profile* profile) {
  if (!profile->GetPrefs()->GetBoolean(kBraveWalletEnabledPref)) {
    return nullptr;  // Pref toggle still requires a restart to take effect
  }
  return static_cast<BraveWalletService*>(
      GetInstance()->GetServiceForBrowserContext(profile, true));
}

// ✅ CORRECT - factory always builds; the service reads the pref at runtime
std::unique_ptr<KeyedService>
BraveWalletServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  return std::make_unique<BraveWalletService>(
      user_prefs::UserPrefs::Get(context), ...);
}
```

**Valid bases for returning `nullptr` from a factory or its accessor:**

- Profile type (incognito, guest, system) — see [ARCH-015](#ARCH-015)
- `BUILDFLAG(ENABLE_*)` feature buildflags
- `base::Feature` flags (stable for the session)
- Managed/policy prefs that are documented to require a restart (short-term;
  ideally decouple)

**Invalid bases:**

- Any user-toggleable pref (e.g. `kPlaylistEnabledPref`,
  `kBraveWalletEnabledPref`)
- Any state that can change while the browser is running

If a feature must be fully disable-able at runtime, the service should remain
instantiated and expose an `IsEnabled()` accessor, or callers should observe the
pref directly.

<a id="ARCH-073"></a>

## ✅ Inject Dependencies at Construction; Don't Reach for Global State or `Browser*`

**Features should take exactly the dependencies they need as constructor
parameters, rather than reaching out to global state (`g_browser_process`,
singletons, `NoDestructor` globals) or accepting a `Browser*` and drilling
through it.** Per the Chromium browser design principles, construction-time
dependency injection is what makes a feature modular, testable, and free of
hidden coupling — this is a design default for all features, not just a fix for
`components/` layering violations (see [ARCH-002](#ARCH-002)).

```cpp
// ❌ WRONG - god-object Browser* drilled for whatever it needs (untestable,
// hidden dependencies, makes modularization impossible)
FooFeature(Browser* browser) : browser_(browser) {}
void FooFeature::DoStuff() {
  DoStuffWith(browser_->GetProfile()->GetPrefs());
}

// ❌ ALSO WRONG - reaching for ambient global state
void FooFeature::DoStuff() {
  auto factory = g_browser_process->shared_url_loader_factory();
}

// ✅ CORRECT - inject exactly what the feature needs at construction
FooFeature(tabs::TabInterface& tab,
           page_actions::PageActionController& page_action_controller)
    : tab_(tab), page_action_controller_(page_action_controller) {}
```

Why construction-time injection is the default:

- **Testability:** dependencies can be substituted directly in unit tests,
  reducing flakiness and preventing test behavior from diverging from
  production.
- **Exposes circular dependencies:** injecting deps surfaces cycles at
  construction/BUILD.gn time — a common source of fragility — instead of hiding
  them behind globals.
- **Reduces coupling:** avoids "spooky action at a distance" where an innocuous
  change breaks a seemingly unrelated feature.

`class Browser` is a god-object anti-pattern; depending on it makes
modularization impossible. Prefer the narrow, specific objects a feature
actually uses (see also [ARCH-003](#ARCH-003) on passing the most specific
dependency).

This applies to any "lookup key" object — a broad handle used to fetch a wide
graph of services, such as `Profile`, `BrowserContext`, `WebContents`,
`TabInterface`, or `Browser`. Prefer injecting the specific dependencies
resolved from the key rather than the key itself, since injecting the key still
lets a feature reach anything reachable from it (undermining testability and
hiding coupling). When a feature genuinely needs the key, inject the key rather
than pulling it from a global.

```cpp
// ❌ WRONG - reaching for a lookup key via global state, then resolving from it
void FooFeature::DoStuff() {
  Profile* profile = ProfileManager::GetActiveUserProfile();
  UseKeyedService(BarServiceFactory::GetForProfile(profile));
}

// ✅ BEST - inject the specific dependency resolved from the key
FooFeature(BarService& bar_service) : bar_service_(bar_service) {}
void FooFeature::DoStuff() { UseKeyedService(bar_service_); }

// ✅ ACCEPTABLE - inject the key itself when it is genuinely required (e.g. tab
// features taking TabInterface); still better than reaching for a global, but
// prefer injecting the resolved dependencies above where practical
FooFeature(Profile& profile) : profile_(profile) {}
```

---

---

<a id="ARCH-074"></a>

## ✅ Own Tab-Scoped Features in `BraveTabFeatures`

**A Brave feature scoped to a tab is a plain class held as a `std::unique_ptr`
member of `BraveTabFeatures` and created in its `Init()`, not a
`WebContentsUserData` tab helper attached in `brave::AttachTabHelpers()`.**
Upstream is moving every desktop tab helper this way
([crbug.com/540709814](https://crbug.com/540709814)), and per the
[Chromium Browser Design Principles](https://chromium.googlesource.com/chromium/src/+/main/docs/chrome_browser_design_principles.md)
`TabHelpers::AttachTabHelpers` becomes remove-only on desktop.

- Desktop: `browser/ui/tabs/brave_tab_features.cc`.
- Android: `browser/android/brave_tab_features.cc`, when the feature also runs
  on Android.
- If other code needs to reach the feature, expose it with UnownedUserData
  (`X::From(tab)`), not `X::FromWebContents()` (see [ARCH-064](#ARCH-064)).
- When the feature sits behind a buildflag, guard its member and accessor in
  `brave_tab_features.h` with the same buildflag as its creation, and put the
  feature in its own gn target that asserts the buildflag, so builds without the
  feature (such as Origin) do not compile it.

```cpp
// ❌ WRONG - a tab-scoped feature attached to the WebContents
// browser/brave_tab_helpers.cc
FooTabHelper::MaybeCreateForWebContents(web_contents);

// ✅ CORRECT - owned by BraveTabFeatures
// browser/ui/tabs/brave_tab_features.cc
void BraveTabFeatures::Init(TabInterface& tab, Profile* profile) {
  TabFeatures::Init(tab, profile);
  if (base::FeatureList::IsEnabled(kFoo)) {
    foo_ = std::make_unique<FooTabFeature>(tab);
  }
}
```

`brave::AttachTabHelpers()` and `brave::AttachPrivacySensitiveTabHelpers()`
remain only for helpers that must also attach to WebContents that are not tabs
(for example, AI chat's associated contents or background contents), which is
the same exception upstream allows. A presubmit check rejects `CreateFor*` calls
in `brave_tab_features.cc` and new ones in `brave_tab_helpers.cc` unless the
helper is on its allowlist.

---

<a id="ARCH-075"></a>

## ❌ Don't Cache the Tab's `WebContents` in a Tab Feature

**On desktop, a tab's `WebContents` is replaced when the tab is discarded, so a
tab feature must not hold on to the `WebContents` it was created with.** The
feature outlives the old contents: an observer bound to it stops receiving
events, and a `WeakPtr` to it becomes null. See the contract on
`TabInterface::GetContents()` in `components/tabs/public/tab_interface.h`.

```cpp
// ❌ WRONG - bound to the contents the tab had at Init()
class FooTabFeature : public content::WebContentsObserver {
 public:
  explicit FooTabFeature(tabs::TabInterface& tab)
      : WebContentsObserver(tab.GetContents()) {}
};

// ✅ CORRECT - follows the tab's contents across discards
class FooTabFeature : public tabs::ContentsObservingTabFeature {
 public:
  explicit FooTabFeature(tabs::TabInterface& tab)
      : ContentsObservingTabFeature(tab) {}
};
```

When a feature only needs the contents occasionally, hold
`raw_ref<tabs::TabInterface>` and call `tab_->GetContents()` at the point of
use. Otherwise subscribe with `TabInterface::RegisterWillDiscardContents()`,
which `ContentsObservingTabFeature` does for you. Android does not replace a
tab's contents, but follow the same pattern there for portability.

A feature in `components/` cannot derive from `ContentsObservingTabFeature`,
which lives in `chrome/`. Subscribe to `RegisterWillDiscardContents()` in the
constructor instead, and in the callback call `Observe(new_contents)` and reset
any state that belongs to the old contents' page.

```cpp
FooTabHelper::FooTabHelper(tabs::TabInterface& tab)
    : WebContentsObserver(tab.GetContents()) {
  will_discard_contents_subscription_ =
      tab.RegisterWillDiscardContents(base::BindRepeating(
          &FooTabHelper::WillDiscardContents, base::Unretained(this)));
}

void FooTabHelper::WillDiscardContents(tabs::TabInterface* tab,
                                       content::WebContents* old_contents,
                                       content::WebContents* new_contents) {
  ResetPageState();
  Observe(new_contents);
}
```

---

<a id="ARCH-076"></a>

## ✅ Guard Test-Only Hooks in Production Code with `CHECK_IS_TEST`

**When production code runs a branch only because a test installed a hook, such
as a `*ForTesting()` callback or override, call `CHECK_IS_TEST()` at the start
of that branch.** It documents that the branch is test-only and crashes if
non-test code ever starts using the hook. NEVER leave such a branch unguarded.

```cpp
// ❌ WRONG - nothing says this branch only runs in tests
void FooTabHelper::NotifyDone(bool result) {
  if (done_callback_for_testing_) {
    std::move(done_callback_for_testing_).Run(result);
  }
}

// ✅ CORRECT - the test-only branch is guarded
void FooTabHelper::NotifyDone(bool result) {
  if (done_callback_for_testing_) {
    CHECK_IS_TEST();
    std::move(done_callback_for_testing_).Run(result);
  }
}
```

Put `CHECK_IS_TEST()` in the branch the hook enables, where test-only behavior
diverges from production. `base/check_is_test.h` says it should not be used
within trivial accessors such as `member_name_for_testing()`, but may be used in
`*ForTesting()` functions to ensure correctness at runtime. `CHECK_IS_TEST()` is
a `CHECK`, so it is fatal in release builds too, unless given a
`base::NotFatalUntil` argument. Include `base/check_is_test.h`.

---

<a id="ARCH-077"></a>

## ✅ Use the Last Committed URL for Feature Logic, Not the Visible URL

**Feature logic should read the last committed URL. Use the visible URL only
when the feature is explicitly tied to what the address bar displays, such as
the toolbar URL or a padlock icon.** This is a Brave rule and is stricter than
upstream. Chromium deprecates `WebContents::GetURL()` and says to pick
`GetVisibleURL()` or `GetLastCommittedURL()` "as appropriate".

The visible URL is usually the last committed URL. It differs while a new
browser-initiated navigation, such as a typed URL or a bookmark, is pending,
because the pending URL is shown. Back and forward navigations do not show the
pending URL, except a browser-initiated one in a new tab where no page has
committed yet. A renderer-initiated pending URL is shown only in a new
unmodified tab. Once another document accesses that tab's initial document, the
visible URL falls back to the last committed entry. Neither pending URL is the
page loaded in the frame. The last committed URL is that page and its security
context.

For an error page, the last committed URL is still the failed destination, not
the error page. Do not use it on its own for security, authorization, or
permission checks. See [ARCH-078](#ARCH-078).

Visible-URL names (do not use for feature state):

- C++ / ObjC++: `WebContents::GetVisibleURL()`,
  `web::WebState::GetVisibleURL()`, `NavigationController::GetVisibleEntry()`.
- Swift (iOS): `visibleURL` on `TabState`, and `url` on `ChromiumTabState` and
  `FakeTabState` (aliases for `visibleURL`). Other types' `url` properties are
  not tab-state aliases. `SessionTab.url` stores a copy of `visibleURL`, so
  review its reads case by case.
- Java (Android): `WebContents.getVisibleUrl()`, `Tab.getUrl()` (its own Javadoc
  notes it can differ from the last committed URL while a navigation is in
  progress).

Deprecated, never use: `WebContents::GetURL()`,
`NavigationController::GetActiveEntry()`.

Last-committed names (use these):

- `RenderFrameHost::GetLastCommittedURL()`, the URL of that frame's document
- `WebContents::GetLastCommittedURL()`, the virtual URL of the primary main
  frame's last committed `NavigationEntry`
- `NavigationController::GetLastCommittedEntry()`
- `web::WebState::GetLastCommittedURL()`
- `web::WebState::GetLastCommittedURLIfTrusted()` (iOS only, returns
  `std::optional<GURL>`). Prefer it when the decision depends on the URL's
  origin. It returns `std::nullopt` when the correctness of the URL's origin is
  not trusted.
- `TabState.lastCommittedURL`, `WebContents.getLastCommittedUrl()`

A virtual URL, from `NavigationEntry::GetVirtualURL()`, is the form meant for
display, such as a URL with a `view-source:` prefix. `NavigationEntry::GetURL()`
is the URL that was actually loaded. `WebContents::GetVisibleURL()` and
`WebContents::GetLastCommittedURL()` both return virtual URLs. When the feature
needs the loaded URL of a frame, use `RenderFrameHost::GetLastCommittedURL()`,
for example `web_contents->GetPrimaryMainFrame()->GetLastCommittedURL()`.

```swift
// ❌ WRONG - a pending URL can decide a feature before it commits
let isSupported = tab.visibleURL?.isPlaylistSupportedSiteURL == true

// ✅ CORRECT - the page that is loaded in the tab
let isSupported = tab.lastCommittedURL?.isPlaylistSupportedSiteURL == true
```

```java
// ❌ WRONG - the visible URL can differ from the loaded page
GURL url = webContents.getVisibleUrl();

// ✅ CORRECT
GURL url = webContents.getLastCommittedUrl();
```

```java
// ❌ WRONG - Tab.getUrl() can differ from the loaded page
GURL url = tab.getUrl();

// ✅ CORRECT - go through WebContents for the committed page;
// getWebContents() is @Nullable, so check it first
WebContents webContents = tab.getWebContents();
GURL url = webContents != null ? webContents.getLastCommittedUrl() : null;
```

```cpp
// ❌ WRONG - the visible URL can differ from the loaded page
const GURL& url = web_contents->GetVisibleURL();

// ✅ CORRECT
const GURL& url = web_contents->GetLastCommittedURL();
```

Do not fall back to the visible URL when the last committed URL is empty or nil.
`GetLastCommittedURL()` can be empty if no navigation has committed, and
`lastCommittedURL ?? visibleURL` reintroduces the bug.

Use the visible URL only when the feature is explicitly tied to what the address
bar displays. Browser tests that assert toolbar or omnibox state are an example
of this exception. A test that asserts `GetVisibleURL()` for feature behavior is
not an address-bar use, so the exception does not cover it.

---

<a id="ARCH-078"></a>

## ✅ Use the Frame's Origin for Security Decisions, Not the URL

**Security and permission decisions should use
`RenderFrameHost::GetLastCommittedOrigin()` for the frame being decided on, and
default to restricted for opaque origins. Do not decide from a raw `GURL`,
except the permission-check URL that
`extensions::util::GetURLForExtensionPermissionCheck(rfh)` returns for extension
code.**

A URL is often not enough for a security decision, because the origin can differ
from the URL in these cases:

- Error pages: the URL is the failed destination, but the origin is opaque. Its
  precursor is usually the destination, but it is empty when the error page
  commits in the current process, such as an unrecoverable error in a subframe.
- `about:blank`, `about:srcdoc`, and `blob:` frames: they inherit the embedder
  frame's origin.
- Sandboxed, `data:`, and `file:` frames: they have opaque origins.

```cpp
// ❌ WRONG - a URL-derived origin is the destination for an error page
url::Origin origin = url::Origin::Create(frame_host->GetLastCommittedURL());
if (!IsValidDappOrigin(origin)) {
  return;
}
BindProvider(frame_host);

// ✅ CORRECT - the origin of the frame that requested the provider
url::Origin origin = frame_host->GetLastCommittedOrigin();
if (!IsValidDappOrigin(origin)) {
  return;
}
BindProvider(frame_host);
```

`IsValidDappOrigin()` rejects opaque origins and any scheme other than http or
https, so error pages and sandboxed frames never receive the provider.

An error page commits in an opaque origin, so an origin-based check does not see
the failed destination URL. Check the frame the decision applies to, not only
the main frame, because error pages can commit in subframes.

`GetTupleOrPrecursorTupleIfOpaque()` returns the precursor of an opaque origin.
Use it only with great caution, because opaque origins should generally not
inherit privileges from their precursor.

Opaque frames default to restricted. For a network request, decide from the
request's `initiator_origin`. Do not give an opaque frame the privileges of an
ancestor frame's origin or of its precursor. A sandboxed frame is opaque so that
it does not get its embedder's privileges.

Extension code should use
`extensions::util::GetURLForExtensionPermissionCheck(rfh)`, the permission-check
URL helper that Chromium directs higher-level layers, such as extensions, to
use. It takes a `RenderFrameHost`.

---

<a id="ARCH-079"></a>

## ❌ Never Use String Matching to Check a URL's Host, Domain, or Origin

**NEVER decide which host, domain, site, or origin a URL belongs to with
substring, prefix, suffix, or regex matching on the URL spec, host, or origin
string. Parse the URL and compare its components with the URL APIs instead. This
is mandatory for any security, privacy, or permission check, where a string
match lets an attacker-controlled URL pass.**

String matching cannot tell the parts of a URL apart. Each of these checks
accepts an attacker URL:

| Check                                                | Passes for                                                   |
| ---------------------------------------------------- | ------------------------------------------------------------ |
| `url.spec().contains("brave.com")`                   | `https://evil.com/?brave.com`                                |
| `base::StartsWith(url.spec(), "https://brave.com")`  | `https://brave.com.evil.com/`, `https://brave.com@evil.com/` |
| `base::EndsWith(url.host(), "brave.com")`            | `https://evilbrave.com/`                                     |
| `url.host().find("brave") != std::string_view::npos` | `https://brave.evil.com/`                                    |

```cpp
// ❌ WRONG - matches evilbrave.com and brave.com.evil.com
if (base::EndsWith(url.host(), "brave.com") ||
    base::StartsWith(url.spec(), "https://brave.com")) {
  GrantAccess();
}

// ✅ CORRECT - brave.com or a subdomain of it, over https only
if (url.SchemeIs(url::kHttpsScheme) && url.DomainIs("brave.com")) {
  GrantAccess();
}
```

Use the API that matches the decision:

- Exact origin: `url::Origin::IsSameOriginWith()`, or `==` between `url::Origin`
  objects.
- Exact host: `url.host() == "brave.com"`.
- Host or any subdomain: `GURL::DomainIs()` or `url::Origin::DomainIs()`. It
  matches on label boundaries, so `DomainIs("brave.com")` accepts
  `search.brave.com` but not `evilbrave.com`. It expects a canonical (lowercase)
  domain, and it does not check the scheme or port, so check `SchemeIs()`
  separately when it matters.
- Same site (eTLD+1): `net::SchemefulSite::IsSameSite()` (includes the scheme),
  or `net::registry_controlled_domains::SameDomainOrHost()` (ignores the scheme)
  with an explicit `PrivateRegistryFilter`. NEVER compare
  `GetDomainAndRegistry()` results with `==`: it returns an empty string for IP
  addresses and hosts without a registrable domain, so unrelated hosts compare
  equal.
- Scheme: `GURL::SchemeIs()`, `SchemeIsHTTPOrHTTPS()`, or
  `SchemeIsCryptographic()`.

Exact membership tests are fine: `kAllowedHosts.contains(url.host())` (or
`std::ranges::contains(kAllowedHosts, url.host())` for an array) looks up the
whole host and is not a substring match. Matching on `url.path()` is also fine
once the scheme and host or origin have been checked with the APIs above. Match
whole path segments, because `base::StartsWith(url.path(), "/admin")` also
matches `/administrator`.

Parse strings into a `GURL` and check `is_valid()` before comparing. The same
rule applies in other languages: in TypeScript, compare `new URL(s).hostname` or
`.origin` instead of calling `includes()` or `startsWith()` on the string; in
Java, use `GURL` or `org.chromium.url.Origin`; in Swift, compare `URL.host` and
`URL.scheme` instead of calling `absoluteString.contains()`.

For a security decision about a frame, check that frame's committed origin
(`RenderFrameHost::GetLastCommittedOrigin()`), not a URL.

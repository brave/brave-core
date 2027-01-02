# Privacy Settings Selection for Sites Tool (PSST)

The feature helps tweak privacy settings on popular websites.

The feature is gated by the `psst::features::kEnablePsst` flag, which is
disabled by default. PSST never runs in off-the-record profiles (private and Tor
windows): not only the diagnostics logging, but the whole flow (rule matching,
script injection, data storage) is skipped there.

## Spec

https://docs.google.com/document/d/1ccnBWBV_KkknZpZYxcOXTwtfIiaSzeLS5dMd08N2pbs/edit?tab=t.0

# PSST Common Workflow

1. The user opens any website.
2. PSST feature detects that it is supported website (it means that browser
   loads PSST CRX component and find the appropriate user and policy scripts).
3. The browser injects the user script into the page. The primary goal of the
   user script is to ensure that the user is signed in to the current website
   and return a list of URLs where we should apply the privacy settings.
   - the results of the user script execution we process here:</br>
     `PsstTabWebContentsObserver::OnUserScriptResult`
4. If the user is not signed in, we just break the flow.
5. To inform the user that the PSST feature is available for a given website, we
   display an infobar:
   `Brave can help you optimize this site's privacy settings. Would you like to review Brave's suggestions?`
6. If the user accepts the infobar prompt, we pass the list of URLs further and
   display a consent modal dialog. In this dialog, the user can choose their
   preferred privacy settings and track the progress of the operation.
7. When the user clicks the OK button, we inject the policy script and execute
   it.
8. The policy script is injected asynchronously: the browser waits until the
   promise returned by the script resolves. The policy script does the next
   things:
   - saves the list of tasks to the page session storage, to be available after
     the next navigation;
   - calculates current progress;
   - takes the first URL (URL_1) and marks it as current;
   - returns the URL to visit next (URL_1) along with the progress and the
     applied tasks list to the back-end:
     `PsstTabWebContentsObserver::OnPolicyScriptResult(base::Value script_result)`</br>
     where after deserialization and validation, we update the flow's status on
     the consent dialog, by calling the UI delegate's method:</br>
     `UpdateTasks(long progress,</br> const std::vector<PolicyTask>& applied_tasks,</br> const mojom::PsstStatus status)`</br>
     where `status` is `kInProgress` while progress < 100, `kCompleted` when it
     reaches 100, and `kFailed` for any flow error.</br>
9. The browser itself performs the navigation: if the returned `next_url` is
   present and is a valid URL, the browser navigates to it. The policy script
   never navigates by itself.
10. When navigation to URL_1 is complete, and it is a supported website, the
    user script is injected and executed. Then the same happens as in points
    #3,4.
11. Since the workflow is running and the consent dialog is visible, we inject
    the policy script again.
12. Once injected, the policy script loads the saved tasks from the page
    storage, takes the current URL (URL_1, see p. #8), and applies the privacy
    setting.
13. Once the privacy setting is applied, the policy script marks the current URL
    as applied, saves all the info to the page storage and returns the updated
    result, where `next_url` is the URL of the next unprocessed task.
14. Then the browser follows `next_url` again (see p. #9) and points #10-13 are
    repeated for each remaining task URL.
15. When all tasks are completed (`progress` reaches 100 and no `next_url` is
    returned), the user sees all status and progress information in the consent
    dialog.

### Workflow failure cases

1. <a id="script-times-out"></a>The script times out or page crashes.</br> This
   happens when an injected script (either from a user or a policy) never
   finishes running. Common causes include an infinite loop, a promise that
   never resolves, or renderer crash can lead to the same situation, when we
   need to stop the process and notify the front end.

#### Handling Script Timeouts and page crashes

The `base::OneShotTimer timeout_timer_;` is used to handle cases when a script
fails to finish running, (i.e.
["The script times out or page crashes"](#script-times-out)).</br> Use the next
method for script execution as it starts the timer first (with interval: 15
seconds):

```
void PsstTabWebContentsObserver::RunWithTimeout(
    const std::string& script,
    bool is_async,
    InsertScriptInPageCallback callback) {
  timeout_timer_.Start(
      FROM_HERE, kScriptTimeout,
      base::BindOnce(&PsstTabWebContentsObserver::OnScriptTimeout,
                     page_weak_factory_.GetWeakPtr()));
  if (is_async) {
    inject_async_script_callback_.Run(script, std::move(callback));
  } else {
    inject_script_callback_.Run(script, std::move(callback));
  }
}

```

Parameters:</br> `const std::string& script` - the script to be injected;</br>
`bool is_async` - selects the injection path: the policy script is injected with
`is_async = true` via the `script_injector` mojom interface
(`RequestAsyncExecuteScript`), which awaits the promise returned by the script
and injects a user activation; the user script is injected with
`is_async = false` via `ExecuteJavaScriptInIsolatedWorld`. Both scripts run in
the isolated world reserved for PSST;</br>
`InsertScriptInPageCallback callback` - callback function that handles the
script result once it executes;

The `PsstTabWebContentsObserver::OnScriptTimeout` is special timeout handler,
which stops the other script execution result handlers by calling the
`page_weak_factory_.InvalidateWeakPtrs();`

# User Controls & Persistence

The browser remembers per-site PSST state in the `BRAVE_PSST` website setting
(`HostContentSettingsMap`), managed by `PsstSettingsService` and keyed by
origin - and, for consent decisions, by the `user_id` returned by the user
script:

- `consent_status` (`kAsk`/`kAllow`/`kBlock`), the `script_version` the user
  consented to, and the `uids_to_perform` selected in the consent dialog;
- per-site infobar counters (shown / declined / "review suggestions").

Profile-level prefs (`components/psst/core/browser/pref_names.h`):
`brave.psst.settings.enable_psst` is the global user toggle, and
`brave.psst.settings.infobar_last_dismissed_time` records the last time the
infobar was dismissed - that suppresses the infobar for every site for the next
30 days.

The PSST omnibar page-action icon provides the user controls: its context menu
offers "don't show for this site" (persists `kBlock` for the origin, cancels any
in-flight flow and hides the UI) and turning the whole feature off
(`enable_psst` set to false).

All PSST data is removed when the user deletes browsing data at
`brave://settings/clearBrowserData`.

# PSST CRX Component

Contains set of rules and scripts for small number of very popular sites
(Google, Facebook, Twitter, Twitch, etc.). Each rule set would be managed in
open source (similar to https://github.com/brave/adblock-lists), and shipped
daily to users.

- Component ID: `bchfnigamfmpeanhekjggkphjfobpipo`
- Component version: served dynamically by the component updater and bumped with
  each shipped rule set, so there is no fixed version to list here

### Component's folder structure:

```
<component id>/<component version>/
 |_ manifest.json
 |_ psst.json
 |_ scripts/
    |_ twitter/
        |_ user.js
        |_ policy.js
    |_ linkedin/
        |_ user.js
        |_ policy.js
```

#### psst.json

Contains a set of rules for each supported website:

Example:

```
[
    {
        "name": "twitter",
        "include": [
            "https://x.com/*"
        ],
        "exclude": [
        ],
        "version": 4,
        "user_script": "user.js",
        "policy_script": "policy.js"
    },
    {
        "name": "linkedin",
        "include": [
            "https://www.linkedin.com/*"
        ],
        "exclude": [
        ],
        "version": 1,
        "user_script": "user.js",
        "policy_script": "policy.js"
    }
]
```

#### Passing parameters to scripts

Both `user.js` and `policy.js` can receive input parameters. Before injecting a
script, the browser prepends a line that defines them as a property on `window`:

```
window.__bravePsstParams = { ... };
<script content>
```

A `window` property is used instead of a top-level `const`/`let` declaration
because:

- the same script can be re-injected into the page (e.g. the policy script runs
  again after each navigation to a task URL) with a different params value each
  time, and re-declaring a `const`/`let` on repeated injection would throw;
- the user script and policy script can both be present in the same page at the
  same time, so they can't each declare a top-level `const params` without
  colliding.

For backward compatibility, the policy script still supports the old way of
receiving parameters via a `const params` variable, in addition to
`window.__bravePsstParams`.

#### Script logging

Both scripts can write to the PSST diagnostics timeline, viewable at
`brave://psst-internals`. The timeline interleaves these entries with the
browser-side ones, so the whole flow can be followed in one place.

Two ways to log, both available as soon as the script starts running:

```js
// Explicit, with an optional structured payload.
psstLog('info', 'found 3 tasks', { taskCount: 3, selector: '#settings-list' })
psstLog('warn', 'settings page layout changed')
psstLog('error', 'toggle not found')

// Or just use console - log/info/warn/error/debug are forwarded automatically
// and still show up in DevTools as usual.
console.warn('retrying')
```

Levels are `debug`, `info`, `warn` and `error`; anything else is recorded as
`info`. The third argument must be a plain object (it is serialized as JSON for
display) and is ignored otherwise.

Don't log user identifiers, session tokens, cookies, or page content. The
timeline is a debugging aid that users can read and copy out of
`brave://psst-internals`, so it should only carry what is needed to follow the
flow's decisions.

`psstLog` is installed only in the isolated world the PSST scripts run in, so
the website can neither see nor call it, and cannot spoof entries. The browser
stamps each entry with the tab, frame and eTLD+1 it came from rather than
trusting the script.

Entries live in memory only — nothing is written to disk or sent off-device, and
they are discarded when the browser exits. Logging is a no-op in private and Tor
windows, and when the PSST feature flag is off.

#### user.js

Script which helps to find the user identifier for the currently-logged-in user
on the current website. We need this in order to apply PSST. The user script
receives `window.__bravePsstParams.countryId`, the user's country code, which
can be used to tailor the returned tasks per country.

The output of user script execution is the `UserScriptResult` JSON object (see
`components/psst/core/common/psst_script_responses.webidl`), which contains the
following fields: `user_id` - contains the identifier of the logged-in user for
the current website. `site_name` - site's name or description that will be shown
on the consent dialog. `tasks` - list of objects where `url` is the URL of the
settings page for the website that we propose to change, `description` is its
description and `uid` is a unique, stable identifier of the task. The consent
dialog lets the user pick which tasks to apply, and only the tasks whose `uid`
the user selected are passed further to the policy script; the selected uids are
persisted per site and user identifier, so `uid` must stay stable between script
versions.

Two optional boolean fields are also part of the schema: `initial_execution` -
tells the browser that this is the first execution of the flow (it resets the
cancelled-flow state); `unexpected_step` - currently parsed and passed along to
the policy script, but has no browser-side behavior yet.

Example:

```
 {
  "user_id": <logged-in user identifier>,
  "site_name": <name of the website or short site description>,
  "tasks": [
      {
        uid:<unique, stable task identifier>,
        url:<setting url, MUST BE UNIQUE>,
        description:<setting description>,
      },
       ....
   ],
  "initial_execution": <optional, true on the first run of the flow>,
  "unexpected_step": <optional>
 }
```

#### policy.js

The policy script takes as parameters the whole output of the user script and
saves the tasks to the page storage. When the policy script is executed and the
page storage already contains the tasks list it takes one task and processes it.
Before injection, the browser filters `tasks` down to the ones the user selected
in the consent dialog (by `uid`) and sets the `initial_execution` flag: `true`
for the first injection that starts the flow and `false` for every re-injection
after a navigation to a task URL (`PrepareParametersForPolicyExecution`). The
parameters are made available on `window.__bravePsstParams`, as described in
[Passing parameters to scripts](#passing-parameters-to-scripts):

##### Policy script parameters:

```
window.__bravePsstParams = {
   "user_id": "<logged-in user identifier>",
   "site_name": "<name of the website or short site description>",
   "initial_execution": true,
   "tasks": [ {
      "uid": "<task uid>",
      "description": "Ads Preferences",
      "url": "https://x.com/settings/ads_preferences"
   } ]
};
<policy script content>
```

##### Policy script result:

The policy script returns the `PolicyScriptResult` object (see
`components/psst/core/common/psst_script_responses.webidl`):

```
{
    "next_url": "https://x.com/settings/ads_preferences",
    "psst": {
        "progress": 50,
        "applied_tasks": [{
          "uid": "<task uid>",
          "description": "Ads Preferences",
          "url": "https://x.com/settings/ads_preferences",
          "error_description": "<optional error description>"
        }]
    }
}
```

- `next_url` - the URL the browser should navigate to next to continue the flow;
  the policy script never navigates by itself (see p. #9 of the Common
  Workflow). Omitted or empty when the script has no more work to do;
- `psst.progress` - script calculates the percent of operation completion (a
  number, 0-100);
- `psst.applied_tasks` - array of the completed tasks, each task is an object
  `uid/url/description/error_description`

# PSST Consent Dialog & Frontend Resources

The PSST feature includes a WebUI dialog for user interaction. All UI code and
resources are located in:

    components/psst/resources/ui/

This dialog is responsible for displaying a list of tasks the PSST feature
intends to apply, along with the progress and status for each task and the
overall global progress.

That directory holds two separate apps: the consent dialog above
(`brave_psst_dialog.tsx` + `components/`) and the `brave://psst-internals`
diagnostics page (`psst_internals.tsx` + `internals/`), which renders the log
timeline described under [Script logging](#script-logging). The script side of
that API is installed by `components/psst/renderer/`.

# PSST Error Reporting

Tasks that fail (a `PolicyTask` with `error_description` in the policy script
result) are accumulated for the current dialog session by
`PsstUiDelegateImpl::RecordFailedTasks`; the set is deduplicated by `uid`. The
consent dialog then offers the user a way to report the failures. The report
travels as:

`ReportFailedContent` (dialog mojom call,
`browser/ui/webui/psst/brave_psst_dialog_handler.cc`) ->
`PsstUiDelegateImpl::SubmitPsstErrorsReport` ->
`PsstReporterService::SubmitPsstErrorsReport` (attaches the installed PSST
component version and the release channel) -> `PsstErrorReportUploader` POSTs
the JSON report to `BUILDFLAG(PSST_REPORT_ENDPOINT)` (buildflag
`psst_report_api_endpoint`, see `components/psst/buildflags/buildflags.gni`).

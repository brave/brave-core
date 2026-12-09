# ZCash wasm core on iOS — summary

Branch `zcash_wasm_prototype`. Plan: `wasm_ios_plan.md`. Stage reports (Russian): `wasm_ios_phase{0..5}_report.md`.

## Goal
Run the ZCash Rust core on iOS the same way as on desktop: compiled to wasm, in a hidden `chrome-untrusted://zcash-core/` page, out of the browser process. The core covers Orchard key derivation, block decoding, the note commitment (shard) tree, proposals, proving and finalizing. On iOS the page runs in a hidden WKWebView, whose WebContent process is separate from the browser process. That keeps seeds and network data outside the browser process, as on desktop.

Enabled by the `brave-wallet-zcash-wasm-core` flag (`kBraveWalletZCashWasmCoreFeature`, off by default). Restart and unlock the wallet after changing it.

## What was done

### И0 — spike (simulator, iOS 26.2)
Answers that shaped the rest (`wasm_ios_phase0_report.md`):
- A WebState that is never put in a window loads the page and runs JS, timers and Workers without throttling.
- A module Worker and its wasm load through the WebUI scheme handler; `mainDocumentURL` is set.
- **No SharedArrayBuffer.** COOP/COEP reach WebKit, but `crossOriginIsolated` stays false for `chrome-untrusted://`. So the synchronous storage channel desktop uses is impossible, and tree calls need snapshots (И4).
- `trustedTypes` is available.
- wasm timings:

  | Operation | Time |
  |---|---|
  | warmup (proving key build) | 5.6 s |
  | proof, 2 actions | 12 s |
  | proof, 4 actions | 22.5 s |
  | decode 1000 actions | 0.3 s |

  The WebContent process peaks at ~200 MB `phys_footprint`.
- MojoFacade: ~21 ms per round trip. Page→browser costs ~75 ms/MB; browser→page ~1.2 s/MB, because bytes arrive as a JSON number array.

### И1 — WebUI infrastructure
- iOS WebUI data sources can opt in to sending the CSP header (`BraveWebUIIOSDataSource::EnableContentSecurityPolicyHeader()`); upstream iOS sends none.
- COOP/COEP and the Worker request workaround turned out to be unnecessary.

### И2 — resources and page
- zcash-core resources (page and Worker bundles, wasm, HTML) are packaged on iOS.
- The HTML loads MojoFacade scripts on iOS, via `preprocess_if_expr`.
- The page detects `trustedTypes` and chooses the Worker transport by checking `crossOriginIsolated`:
  - with SharedArrayBuffer (desktop): the existing synchronous channel;
  - without it (iOS): secrets travel in the call message, with their buffer transferred to the Worker and wiped there.

### И3 — secrets as bytes
- `union ZCashCoreSecret { region; bytes }` in `zcash_core.mojom`.
- The client sends `bytes` on iOS, since MojoFacade has no shared memory; elsewhere it sends `region` and checks the page zeroed it.
- Pending secrets are wiped if a call is never sent. The page wipes secrets after their one use, including when the Worker fails to start.

### И4 — snapshot mode for tree storage
- Rust core: `SnapshotBackend`. The call runs on a snapshot of the tree's records and returns an ordered journal of writes.
- A partial snapshot that turns out to be missing a shard is reported as incomplete. Its result is discarded and the runner retries once with every shard.
- C++ `ZCashShardStoreImpl::Snapshot()` / `ApplyWrites()`: the journal is replayed through the same overlay logic and validation as live mode, then saved with the same `Commit()` in one transaction with the notes.
- `ZCashCoreTreeRunner` uses snapshots when `ZCashCoreLauncher::SupportsSyncStorage()` is false. It loads:
  - insert: shards from the insert point, plus the last shard;
  - witness: the note's shard, plus the last shard;
  - rewind: everything.
- Deviation from the plan: a write journal instead of a final-state diff. Live and snapshot modes therefore behave the same by construction.

### И5 — iOS host
- `BackgroundWebState` (`components/background_web_contents/ios`): the iOS implementation of `BackgroundWebContents`, a WebState that is never shown.
- `ZCashCoreHostControllerIOS`:
  - uses the regular `ProfileIOS`;
  - reports no sync storage, so tree calls use snapshots;
  - accepts one page per launch, and survives the WebContent process dying (the next call relaunches);
  - stops when the app goes to the background if no calls are running or queued.
- `ZCashCorePageBindingIOS` and `UntrustedZCashCoreUI`: only the launcher's hidden WebState can bind `ZCashCoreHost`. The page is served with the desktop CSP.
- `BraveWalletServiceDelegateIos::CreateZCashCoreLauncher()` returns the iOS host. The iOS flag entry is added.

### Diagnostics
`LOG(ERROR)` lines prefixed `ZCash wasm core` cover:
- every call sent and replied to, with timing and error;
- launch, bind, disconnect, idle stop;
- tree mode per operation, snapshot sizes, writes, retries;
- host lifecycle.

To check that wasm is in use, filter the log on that prefix, or open the hidden `chrome-untrusted://zcash-core/` page in Safari Web Inspector, which needs Brave's web inspector setting on.

With the flag on, these go through the core: key derivation on unlock, block decoding, the shard tree, propose, proving and finalize. The last two also need `kBraveWalletZCashRustTxBuilderFeature`, which is on by default. Networking, storage and transparent signing stay native.

## Verification
Builds were done on the iOS simulator only (Debug, arm64). The full app build (`pnpm run build Debug --target_os=ios --target_arch=arm64 --target_environment=simulator`) passes, and so does `gn check` for the touched targets.

Tests on the iPhone 17 Pro simulator, iOS 26.2 — all passing:

| Suite | What it covers |
|---|---|
| `ZCashCoreHostIOSTest.*` | launch/bind/call; relaunch after WebContent crash; nothing bound in a regular tab; **`ShardTreeMatchesNative`** (runner in snapshot mode through the real host, page and wasm matches the native tree after three insert batches and after a rewind) |
| `ZCashCorePageTest.*` | page under CSP; `CalculateFee`; `DeriveOrchardAccounts` from bytes matches zcash-test-vectors, and no seed is left in wasm memory; snapshot calls |
| `ZCashCoreSpikeTest.*` | И0 measurements |
| `WebUITest.*` | including CSP opt-in |
| `ZCashCoreClientTest.*`, `ZCashShardStoreImplTest.*`, `ZCashWalletService*` | client and store unittests on iOS |

## Possible issues and open items

### Not verified
- **Rust unit tests** in `core/src/snapshot.rs` were never run. `cargo test` and running the test binary in the simulator were both blocked by the permission classifier. They compile, and `ShardTreeMatchesNative` on iOS exercises the same code end to end. To run them:
  ```
  cd components/brave_wallet/browser/zcash/rust/wasm && \
    PATH=<src>/third_party/rust-toolchain/bin:$PATH \
    cargo test -p zcash_wallet_core --offline --locked --target-dir /tmp/zcash_core_cargo
  ```
  In `matches_live_backend`, the heuristic `retries < 9` may fail. If so, partial snapshots save nothing for inserts.
- **Desktop was not built.** These changes touch shared code:
  - page and Worker TypeScript;
  - the mojom union and snapshot calls;
  - client, store and runner;
  - launcher (`zcash_core_launcher.cc`, new);
  - desktop host (logging);
  - `zcash_core_browsertest.cc`, now parameterized `Live`/`Snapshot`.

  This needs `brave_browser_tests --filter='ZCashCore*'` and `brave_components_unittests --filter='ZCashCoreClientTest.*:ZCashShardStoreImplTest.*:ZCashWalletService*'` on desktop.
- **No device testing.** Not yet checked:
  - jetsam with the ~200 MB WebContent peak on older devices;
  - background suspension and kill behaviour;
  - real testnet sync, shield, O→T and IW→IW sends;
  - lock/unlock.
- **iOS 18 and iOS 27 simulators not tested.** No iOS 18 runtime is installed, and there's no iOS 27 device.
- Snapshot and write-journal sizes on real chain data are not measured.

### Design risks
- **Residual secret copies on iOS.** The browser can't check that the page wiped a bytes secret. Copies remain until freed or garbage-collected:
  - the vector in the mojom union;
  - the mojo message buffer;
  - the MojoFacade JSON script string in JSC;
  - temporaries in the page's bindings decoder.

  They last only as long as the WebContent process (idle timeout, background stop, relaunch). This needs a security review.
- **MojoFacade cost.** Browser→page transfer is ~1.2 s/MB. Large snapshots, for example a full-shard retry on a long history or a rewind, could be slow. Possible mitigations: base64 for that direction in the facade, or batching `DecodeActions` and the snapshots.
- **Memory.** wasm linear memory only grows, reaching ~143 MB after a 4-action proof. Restarting the Worker or host after proving would give it back.
- **Witness per note.** Each note gets its own snapshot. Spends with many notes repeat the transfer.
- **Untrusted CSP defaults don't apply** to iOS sources named by host. `BraveURLDataSourceIOS` checks `GURL(GetSource()).SchemeIs(chrome-untrusted)`, which is never true for a bare host. The zcash page sets every directive explicitly. Other untrusted sources that opt in to CSP must do the same.
- **Ironwood retained checkpoints** aren't persisted, in live mode either. The snapshot copies this via `persists_retained`, so it isn't new, but it still looks like an existing quirk worth checking.
- **Modes share one database.** Native and wasm trees use the same records (shard level 16). Switching the flag on a wallet that synced natively hasn't been tested.
- **Diagnostic logging.** It is noisy at `LOG(ERROR)`: several lines per sync batch. Lower it to `VLOG(1)` before shipping.
- **Spike code.** `ZCashCoreSpikeTest`, its Worker, page and echo mojom are prototype code in the test resources. Decide whether to keep them.

## Remaining plan
- **И6:** device tests, testnet runs and measurements (proving, decode, tree calls over 1024 blocks, memory, snapshot sizes).
- **И7:** enable on Nightly after И6 passes. Removing the native cxx path on iOS goes with stage 8 of the overall plan.

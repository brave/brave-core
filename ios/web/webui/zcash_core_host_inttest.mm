// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// ZCashCoreHostControllerIOS with ZCashCoreClient and the real zcash-core
// page and wasm core (stage И5 of wasm_ios_plan.md).

#import <WebKit/WebKit.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/to_vector.h"
#include "base/files/scoped_temp_dir.h"
#include "base/memory/raw_ptr.h"
#include "base/test/ios/wait_util.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/internal/orchard_block_scanner.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_storage.h"
#include "brave/components/brave_wallet/browser/internal/orchard_sync_state.h"
#include "brave/components/brave_wallet/browser/zcash/rust/orchard_test_utils.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_tree_runner.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "brave/ios/browser/brave_wallet/zcash_core/zcash_core_host_controller_ios.h"
#include "brave/ios/browser/brave_wallet/zcash_core/zcash_core_ui.h"
#include "ios/components/webui/web_ui_url_constants.h"
#include "ios/web/public/navigation/navigation_manager.h"
#include "ios/web/public/test/fakes/fake_web_client.h"
#include "ios/web/public/test/navigation_test_util.h"
#include "ios/web/public/test/web_test_with_web_state.h"
#include "ios/web/public/web_state.h"
#include "ios/web/public/webui/web_ui_ios_controller_factory.h"
#import "ios/web/test/wk_web_view_crash_utils.h"
#import "ios/web/web_state/ui/crw_web_controller.h"
#include "ios/web/web_state/web_state_impl.h"
#include "url/gurl.h"

using base::test::ios::kWaitForPageLoadTimeout;
using base::test::ios::WaitUntilConditionOrTimeout;

namespace brave_wallet {

namespace {

// Launch includes loading the page and compiling the wasm module.
constexpr base::TimeDelta kCallTimeout = base::Seconds(60);

using FeeFuture = base::test::TestFuture<std::optional<uint64_t>,
                                         const std::optional<std::string>&>;

class TestWebClient : public web::FakeWebClient {
 public:
  // FakeWebClient already registers kChromeUIUntrustedScheme.
  bool IsAppSpecificURL(const GURL& url) const override {
    return FakeWebClient::IsAppSpecificURL(url) ||
           url.SchemeIs(kChromeUIUntrustedScheme);
  }
};

// Only the zcash-core WebUI, as BraveWebUIControllerFactory creates it.
class ZCashCoreUIFactory : public web::WebUIIOSControllerFactory {
 public:
  std::unique_ptr<web::WebUIIOSController> CreateWebUIIOSControllerForURL(
      web::WebUIIOS* web_ui,
      const GURL& url) const override {
    if (!url.SchemeIs(kChromeUIUntrustedScheme) ||
        url.host() != kUntrustedZCashCoreHost) {
      return nullptr;
    }
    return std::make_unique<UntrustedZCashCoreUI>(web_ui, url);
  }

  NSInteger GetErrorCodeForWebUIURL(const GURL& url) const override {
    return url.SchemeIs(kChromeUIUntrustedScheme) ? 0
                                                  : NSURLErrorUnsupportedURL;
  }
};

mojom::ZCashCoreFeeShapePtr TransparentShape() {
  auto shape = mojom::ZCashCoreFeeShape::New();
  shape->transparent_inputs = 1;
  shape->transparent_outputs = 1;
  return shape;
}

}  // namespace

class ZCashCoreHostIOSTest : public web::WebTestWithWebState {
 protected:
  ZCashCoreHostIOSTest()
      : WebTestWithWebState(std::make_unique<TestWebClient>()) {}

  void SetUp() override {
    WebTestWithWebState::SetUp();
    web::WebUIIOSControllerFactory::RegisterFactory(&factory_);
    auto host = std::make_unique<ZCashCoreHostControllerIOS>(GetBrowserState());
    host_ = host.get();
    client_ = std::make_unique<ZCashCoreClient>(std::move(host));
  }

  void TearDown() override {
    host_ = nullptr;
    client_.reset();
    web::WebUIIOSControllerFactory::DeregisterFactory(&factory_);
    WebTestWithWebState::TearDown();
  }

  // Waits for `future` while pumping both the message loop and the NSRunLoop
  // WebKit replies on.
  template <typename Future>
  [[nodiscard]] bool WaitFor(Future& future) {
    return WaitUntilConditionOrTimeout(kCallTimeout,
                                       /*run_message_loop=*/true, ^{
                                         return future.IsReady();
                                       });
  }

  // Runs CalculateFee through the hidden page; launches the host if needed.
  void ExpectFee() {
    FeeFuture fee;
    client_->CalculateFee(TransparentShape(), fee.GetCallback());
    ASSERT_TRUE(WaitFor(fee));
    EXPECT_EQ(fee.Get<1>(), std::nullopt);
    // ZIP 317: two logical actions.
    EXPECT_EQ(fee.Get<0>(), 10000u);
  }

  bool HostOffersCoreHost(web::WebState* web_state) {
    return web_state->GetInterfaceBinderForMainFrame()->IsAllowedForOrigin(
        GURL(kUntrustedZCashCoreURL), mojom::ZCashCoreHost::Name_);
  }

  ZCashCoreUIFactory factory_;
  std::unique_ptr<ZCashCoreClient> client_;
  raw_ptr<ZCashCoreHostControllerIOS> host_ = nullptr;
};

// The client launches the hidden page on the first call, which binds the
// core and serves it from the wasm core; tree calls take snapshots.
TEST_F(ZCashCoreHostIOSTest, LaunchBindAndCall) {
  EXPECT_FALSE(client_->SupportsSyncStorage());
  ASSERT_NO_FATAL_FAILURE(ExpectFee());
  EXPECT_TRUE(client_->IsBoundForTesting());
  web::WebState* hidden = host_->GetWebStateForTesting();
  ASSERT_TRUE(hidden);
  EXPECT_EQ(hidden->GetLastCommittedURL(), GURL(kUntrustedZCashCoreURL));
  EXPECT_TRUE(HostOffersCoreHost(hidden));
}

// A dead WebContent process (jetsam, crash) fails nothing forever: the host
// goes away and the next call relaunches it.
TEST_F(ZCashCoreHostIOSTest, RelaunchesAfterWebContentProcessDies) {
  ASSERT_NO_FATAL_FAILURE(ExpectFee());
  web::WebState* hidden = host_->GetWebStateForTesting();
  ASSERT_TRUE(hidden);
  StopObservingWebStatesForRenderProcessGone();
  WKWebView* web_view =
      [web::WebStateImpl::FromWebState(hidden)->GetWebController()
          ensureWebViewCreated];
  web::SimulateWKWebViewCrash(web_view);
  ASSERT_TRUE(
      WaitUntilConditionOrTimeout(kWaitForPageLoadTimeout,
                                  /*run_message_loop=*/true, ^{
                                    return !client_->IsBoundForTesting();
                                  }));
  EXPECT_FALSE(host_->GetWebStateForTesting());

  ASSERT_NO_FATAL_FAILURE(ExpectFee());
  EXPECT_TRUE(client_->IsBoundForTesting());
}

// chrome-untrusted://zcash-core/ in a regular tab binds nothing.
TEST_F(ZCashCoreHostIOSTest, NotBoundInRegularTab) {
  GURL url(kUntrustedZCashCoreURL);
  web::test::LoadUrl(web_state(), url);
  web_state()->GetNavigationManager()->LoadIfNecessary();
  ASSERT_TRUE(WaitUntilConditionOrTimeout(kWaitForPageLoadTimeout,
                                          /*run_message_loop=*/true, ^{
                                            return !web_state()->IsLoading();
                                          }));
  ASSERT_EQ(url, web_state()->GetLastCommittedURL());
  EXPECT_FALSE(HostOffersCoreHost(web_state()));
  EXPECT_FALSE(client_->IsBoundForTesting());
}

namespace {

using StorageFuture = base::test::TestFuture<
    base::expected<OrchardStorage::Result, OrchardStorage::Error>>;
using WitnessFuture = base::test::TestFuture<
    base::expected<std::vector<OrchardInput>, OrchardStorage::Error>>;

// As zcash_core_browsertest.cc.
constexpr uint32_t kFirstBlock = 1000;
constexpr uint32_t kLeavesPerBlock = 5;
constexpr uint32_t kLeaves = 60;

uint32_t BlockOf(uint32_t position) {
  return kFirstBlock + position / kLeavesPerBlock;
}

bool IsMarked(uint32_t position) {
  return position % 3 == 1;
}

bool EndsBlock(uint32_t position) {
  return position % kLeavesPerBlock == kLeavesPerBlock - 1;
}

// One scan result inserting leaves [start, end), in both encodings.
OrchardBlockScanner::Result CoreScanResult(uint32_t start, uint32_t end) {
  OrchardBlockScanner::Result result;
  result.orchard = OrchardBlockScanner::PoolResult(
      {}, {}, nullptr, BlockOf(end - 1), std::string(64, '0'));
  auto request = mojom::ZCashCoreTreeInsertRequest::New();
  request->start_position = start;
  for (uint32_t i = start; i < end; ++i) {
    request->commitments.push_back(mojom::ZCashCoreCommitment::New(
        base::ToVector(orchard::CreateMockCommitmentValue(i, 1)), IsMarked(i),
        EndsBlock(i), EndsBlock(i) ? BlockOf(i) : 0));
  }
  result.orchard.core_insert_request = std::move(request);
  return result;
}

OrchardBlockScanner::Result NativeScanResult(uint32_t start, uint32_t end) {
  auto builder = orchard::CreateTestingDecodedBundleBuilder();
  OrchardTreeState tree_state;
  tree_state.block_height = BlockOf(start);
  tree_state.tree_size = start;
  builder->SetPriorTreeState(std::move(tree_state));
  for (uint32_t i = start; i < end; ++i) {
    builder->AddCommitment(OrchardCommitment(
        orchard::CreateMockCommitmentValue(i, 1), IsMarked(i),
        EndsBlock(i) ? std::optional<uint32_t>(BlockOf(i)) : std::nullopt));
  }
  OrchardBlockScanner::Result result;
  result.orchard = OrchardBlockScanner::PoolResult(
      {}, {}, builder->Complete(), BlockOf(end - 1), std::string(64, '0'));
  return result;
}

std::vector<OrchardInput> MarkedInputsBefore(uint32_t checkpoint) {
  std::vector<OrchardInput> inputs;
  for (uint32_t i = 0; i < kLeaves; ++i) {
    if (IsMarked(i) && i < (checkpoint - kFirstBlock + 1) * kLeavesPerBlock) {
      inputs.emplace_back().note.orchard_commitment_tree_position = i;
    }
  }
  return inputs;
}

}  // namespace

// The tree runner on iOS, where the core has no sync storage and works on
// snapshots, gives the same witnesses as the in-process tree after inserts
// in several batches and after a rewind (zcash_core_browsertest.cc's
// ShardTreeMatchesNative).
TEST_F(ZCashCoreHostIOSTest, ShardTreeMatchesNative) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir core_dir;
  base::ScopedTempDir native_dir;
  ASSERT_TRUE(core_dir.CreateUniqueTempDir());
  ASSERT_TRUE(native_dir.CreateUniqueTempDir());
  OrchardSyncState::SequenceBound core_state(
      OrchardSyncState::CreateSyncStateSequence(),
      OrchardSyncState::CreateSyncState(core_dir.GetPath()));
  OrchardSyncState::SequenceBound native_state(
      OrchardSyncState::CreateSyncStateSequence(),
      OrchardSyncState::CreateSyncState(native_dir.GetPath()));
  ZCashCoreTreeRunner runner(*client_, core_state);

  auto account_id = MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                            mojom::KeyringId::kZCashMainnet,
                                            mojom::AccountKind::kDerived, 0);
  for (auto* state : {&core_state, &native_state}) {
    StorageFuture registered;
    state->AsyncCall(&OrchardSyncState::RegisterAccount)
        .WithArgs(account_id.Clone(), uint64_t{kFirstBlock - 1})
        .Then(registered.GetCallback());
    ASSERT_TRUE(WaitFor(registered));
    ASSERT_TRUE(registered.Get().has_value());
  }

  for (auto [start, end] :
       {std::pair{0u, 20u}, std::pair{20u, 35u}, std::pair{35u, kLeaves}}) {
    StorageFuture core_applied;
    runner.ApplyScanResults(account_id.Clone(), CoreScanResult(start, end),
                            core_applied.GetCallback());
    ASSERT_TRUE(WaitFor(core_applied));
    ASSERT_TRUE(core_applied.Get().has_value())
        << core_applied.Get().error().message;
    StorageFuture native_applied;
    native_state.AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id.Clone(), NativeScanResult(start, end))
        .Then(native_applied.GetCallback());
    ASSERT_TRUE(WaitFor(native_applied));
    ASSERT_TRUE(native_applied.Get().has_value());
  }

  // Core and native agree: both fail, or both give the same witnesses.
  auto expect_same_witnesses = [&](uint32_t checkpoint) -> bool {
    SCOPED_TRACE(checkpoint);
    auto inputs = MarkedInputsBefore(checkpoint);
    WitnessFuture core_witness;
    runner.CalculateWitness(OrchardPool::kOrchard, account_id.Clone(), inputs,
                            checkpoint, core_witness.GetCallback());
    WitnessFuture native_witness;
    native_state.AsyncCall(&OrchardSyncState::CalculateWitnessForCheckpoint)
        .WithArgs(OrchardPool::kOrchard, account_id.Clone(), inputs, checkpoint)
        .Then(native_witness.GetCallback());
    EXPECT_TRUE(WaitFor(core_witness));
    EXPECT_TRUE(WaitFor(native_witness));
    EXPECT_EQ(core_witness.Get().has_value(), native_witness.Get().has_value());
    if (!core_witness.Get().has_value() || !native_witness.Get().has_value()) {
      return false;
    }
    EXPECT_EQ(core_witness.Get()->size(), inputs.size());
    for (size_t i = 0; i < inputs.size(); ++i) {
      EXPECT_TRUE(core_witness.Get()->at(i).witness);
      EXPECT_EQ(core_witness.Get()->at(i).witness,
                native_witness.Get()->at(i).witness);
    }
    return true;
  };
  EXPECT_TRUE(expect_same_witnesses(BlockOf(kLeaves - 1)));
  EXPECT_TRUE(expect_same_witnesses(BlockOf(29)));

  const uint32_t rewind_to = BlockOf(24);
  StorageFuture core_rewound;
  runner.Rewind(account_id.Clone(), rewind_to, std::string(64, '0'),
                core_rewound.GetCallback());
  ASSERT_TRUE(WaitFor(core_rewound));
  ASSERT_TRUE(core_rewound.Get().has_value())
      << core_rewound.Get().error().message;
  StorageFuture native_rewound;
  native_state.AsyncCall(&OrchardSyncState::Rewind)
      .WithArgs(account_id.Clone(), rewind_to, std::string(64, '0'))
      .Then(native_rewound.GetCallback());
  ASSERT_TRUE(WaitFor(native_rewound));
  ASSERT_TRUE(native_rewound.Get().has_value());
  // The rewind checkpoint itself is kept, as are earlier ones.
  EXPECT_TRUE(expect_same_witnesses(rewind_to));
  EXPECT_TRUE(expect_same_witnesses(BlockOf(19)));
  // Later checkpoints are gone from both.
  EXPECT_FALSE(expect_same_witnesses(BlockOf(kLeaves - 1)));
}

}  // namespace brave_wallet

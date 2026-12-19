// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/psst/psst_tab_web_contents_observer.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/json/json_writer.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/test/bind.h"
#include "base/test/mock_callback.h"
#include "base/test/scoped_command_line.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/browser/psst/psst_settings_service_factory.h"
#include "brave/components/psst/core/browser/pref_names.h"
#include "brave/components/psst/core/browser/psst_log_service.h"
#include "brave/components/psst/core/browser/psst_rule_registry.h"
#include "brave/components/psst/core/common/features.h"
#include "brave/components/psst/core/common/psst_script_responses.h"
#include "build/build_config.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "components/metrics/metrics_state_manager.h"
#include "components/metrics/test/test_enabled_state_provider.h"
#include "components/prefs/testing_pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "components/variations/service/test_variations_service.h"
#include "components/variations/variations_switches.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "content/public/test/web_contents_tester.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

using ::testing::_;
using ::testing::InvokeArgument;

namespace psst {

namespace {
constexpr base::TimeDelta kScriptTimeout = base::Seconds(15);

MATCHER_P4(PsstWebsiteSettingsEq,
           consent_status,
           script_version,
           user_id,
           uids_to_perform,
           "PsstWebsiteSettings with consent_status=" +
               ::testing::PrintToString(consent_status) +
               ", script_version=" + ::testing::PrintToString(script_version) +
               ", user_id=" + ::testing::PrintToString(user_id) +
               ", uids_to_perform=" +
               ::testing::PrintToString(uids_to_perform)) {
  return arg.consent_status == consent_status &&
         arg.script_version == script_version && arg.user_id == user_id &&
         arg.uids_to_perform == uids_to_perform;
}

std::string WithCountryIdParams(const std::string& script,
                                const std::string& country_id = "") {
  return base::StrCat(
      {"window.__bravePsstParams = ",
       base::WriteJsonWithOptions(
           base::Value(base::DictValue().Set("countryId", country_id)),
           base::JSONWriter::OPTIONS_PRETTY_PRINT)
           .value(),
       ";\n", script});
}

// A user script result that drives the whole flow: it has a user id and a task
// for `page_url`, so it shows the consent dialog and runs the policy script.
// `initial_execution` tells the observer whether this starts a new logical flow
// or continues the one started on a previous page.
base::Value CreateUserScriptResult(const std::string& user_id,
                                   bool initial_execution,
                                   const GURL& page_url) {
  return base::Value(
      base::DictValue()
          .Set("initial_execution", initial_execution)
          .Set("user_id", user_id)
          .Set("site_name", "example")
          .Set("tasks",
               base::ListValue().Append(base::DictValue()
                                            .Set("uid", "1")
                                            .Set("url", page_url.spec())
                                            .Set("description", "settings"))));
}

std::string WithPsstParams(const base::Value& params,
                           const std::string& script) {
  return base::StrCat({"window.__bravePsstParams = ",
                       base::WriteJsonWithOptions(
                           params, base::JSONWriter::OPTIONS_PRETTY_PRINT)
                           .value(),
                       ";\n", script});
}

// A rule covering every origin used as a navigation URL in this file, so
// MatchedRule::ShouldInsertScript() behaves like a real rule would for a
// next_url within the matched site.
PsstRule CreateTestPsstRule() {
  static constexpr char kRulesJson[] = R"([{
    "include": [
      "https://*.example1.com/*",
      "https://*.example2.com/*",
      "https://*.example.com/*"
    ],
    "exclude": [],
    "name": "name",
    "version": 1,
    "user_script": "user.js",
    "policy_script": "policy.js"
  }])";
  auto rules = PsstRule::ParseRules(kRulesJson);
  CHECK(rules && rules->size() == 1u);
  return (*rules)[0];
}

}  // namespace

class DocumentOnLoadObserver : public content::WebContentsObserver {
 public:
  explicit DocumentOnLoadObserver(content::WebContents* web_contents)
      : content::WebContentsObserver(web_contents) {}
  void Wait() { loop_.Run(); }

 private:
  void DocumentOnLoadCompletedInPrimaryMainFrame() override { loop_.Quit(); }

  base::RunLoop loop_;
};

class MockPsstRuleRegistry final : public PsstRuleRegistry {
 public:
  MockPsstRuleRegistry() = default;
  ~MockPsstRuleRegistry() = default;

  MOCK_METHOD(void,
              CheckIfMatch,
              (const GURL&,
               base::OnceCallback<void(std::unique_ptr<MatchedRule>)>,
               base::OnceClosure),
              (override));

  MOCK_METHOD(void,
              LoadRules,
              (const base::FilePath& path, PsstRuleRegistry::OnLoadCallback cb),
              (override));
};

// testing::InvokeArgument<N> does not work with base::OnceCallback, so we
// define our own gMock action to run the 2nd argument.
ACTION_P(CheckIfMatchCallback, loop, match_rule) {
  std::move(
      const_cast<base::OnceCallback<void(std::unique_ptr<MatchedRule>)>&>(arg1))
      .Run(base::WrapUnique(match_rule));
  loop->Quit();
}

ACTION_P(CheckIfMatchFailsCallback, loop) {
  std::move(
      const_cast<base::OnceCallback<void(std::unique_ptr<MatchedRule>)>&>(arg1))
      .Run(nullptr);
  loop->Quit();
}

// Simulates no rule matching the URL at al. This is what
// PsstRuleRegistryImpl::CheckIfMatch does when no rule's pattern matches.
ACTION_P(CheckIfMatchNoRuleFoundCallback, loop) {
  std::move(const_cast<base::OnceClosure&>(arg2)).Run();
  loop->Quit();
}

ACTION(CheckIfMatchWithoutRule) {
  std::move(
      const_cast<base::OnceCallback<void(std::unique_ptr<MatchedRule>)>&>(arg1))
      .Run(nullptr);
}

// testing::InvokeArgument<N> does not work with base::OnceCallback, so we
// define our own gMock action to run the 2nd argument.
ACTION_P(InsertScriptInPageCallback, future, value) {
  std::move(
      const_cast<PsstTabWebContentsObserver::InsertScriptInPageCallback&>(arg1))
      .Run(value.Clone());
  future->SetValue(value.Clone());
}

ACTION_P(InsertPolicyScriptInPageCallback, future, value) {
  std::move(
      const_cast<PsstTabWebContentsObserver::InsertScriptInPageCallback&>(arg1))
      .Run(value.Clone());
  future->SetValue(value.Clone());
}

// Captures the script result callback instead of running it, so that the test
// can decide when (and after which navigations) it is invoked.
ACTION_P(HoldInsertScriptInPageCallback, holder) {
  *holder = std::move(
      const_cast<PsstTabWebContentsObserver::InsertScriptInPageCallback&>(
          arg1));
}

ACTION_P(ShowCallback, future, urls_to_skip) {
  std::move(const_cast<PsstTabWebContentsObserver::ConsentCallback&>(arg4))
      .Run(urls_to_skip);
  future->SetValue();
}

ACTION_P(InsertScriptInPageDelayedCallback,
         future,
         task_environment,
         delay_in_secs,
         value) {
  task_environment->GetMainThreadTaskRunner()->PostDelayedTask(
      FROM_HERE,
      base::BindLambdaForTesting(
          [callback = std::move(
               const_cast<
                   PsstTabWebContentsObserver::InsertScriptInPageCallback&>(
                   arg1)),
           fut = future, val = value.Clone()]() {
            std::move(
                const_cast<
                    PsstTabWebContentsObserver::InsertScriptInPageCallback&>(
                    callback))
                .Run(val.Clone());
            fut->SetValue(val.Clone());
          }),
      base::Seconds(delay_in_secs));
  task_environment->FastForwardBy(base::Seconds(delay_in_secs));
}

class MockUiDelegate : public PsstTabWebContentsObserver::PsstUiDelegate {
 public:
  MockUiDelegate() = default;
  ~MockUiDelegate() override = default;

  MOCK_METHOD(
      void,
      Show,
      (url::Origin origin,
       PsstWebsiteSettings dialog_data,
       const int rule_version,
       std::optional<UserScriptResult> user_script_result,
       PsstTabWebContentsObserver::ConsentCallback apply_changes_callback),
      (override));

  MOCK_METHOD(void, HideAll, (), (override));

  MOCK_METHOD(void,
              UpdateTasks,
              (long progress,
               const std::vector<PolicyTask>& applied_tasks,
               const mojom::PsstStatus status),
              (override));

  MOCK_METHOD(std::optional<PsstWebsiteSettings>,
              GetPsstWebsiteSettings,
              (const url::Origin& origin, const std::string& user_id),
              (override));

  MOCK_METHOD(void,
              SetLogicalFlowCancelCallback,
              (base::RepeatingClosure cancel_callback),
              (override));

  MOCK_METHOD(bool, IsPsstEnabled, (), (override));
};

class PsstTabWebContentsObserverUnitTestBase
    : public ChromeRenderViewHostTestHarness {
 public:
  PsstTabWebContentsObserverUnitTestBase()
      : ChromeRenderViewHostTestHarness(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}
  ~PsstTabWebContentsObserverUnitTestBase() override = default;

  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();

    psst::RegisterProfilePrefs(prefs_.registry());
    rule_registry_ = std::make_unique<MockPsstRuleRegistry>();

    auto ui_delegate = std::make_unique<MockUiDelegate>();
    ui_delegate_ = ui_delegate.get();
    ON_CALL(*ui_delegate_, IsPsstEnabled())
        .WillByDefault(testing::Return(true));

    ON_CALL(mock_tab, GetContents())
        .WillByDefault(testing::Return(web_contents()));

    psst_settings_service_ =
        PsstSettingsServiceFactory::GetInstance()->GetForProfile(profile());

    variations::TestVariationsService::RegisterPrefs(
        variations_local_state_.registry());
    metrics_state_manager_ = metrics::MetricsStateManager::Create(
        &variations_local_state_, &enabled_state_provider_,
        /*backup_registry_key=*/std::wstring(),
        /*user_data_dir=*/base::FilePath());
    variations_service_ = std::make_unique<variations::TestVariationsService>(
        &variations_local_state_, metrics_state_manager_.get());

    log_service_ = std::make_unique<PsstLogService>();

    psst_web_contents_observer_ = base::WrapUnique<PsstTabWebContentsObserver>(
        new PsstTabWebContentsObserver(
            mock_tab, rule_registry_.get(), psst_settings_service_,
            variations_service_.get(), log_service_.get(),
            std::move(ui_delegate)));
    psst_web_contents_observer_->SetInjectScriptCallback(
        inject_script_callback_.Get());
    psst_web_contents_observer_->SetInjectAsyncScriptCallback(
        inject_async_script_callback_.Get());
  }

  void TearDown() override {
    ui_delegate_ = nullptr;
    psst_web_contents_observer_.reset();
    log_service_.reset();
    psst_settings_service_ = nullptr;
    ChromeRenderViewHostTestHarness::TearDown();
  }

  MockPsstRuleRegistry& psst_rule_registry() { return *rule_registry_.get(); }

  MatchedRule* CreateMatchedRule(const std::string& user_script,
                                 const std::string& policy_script,
                                 int version = 1) {
    return new MatchedRule("name", user_script, policy_script, version,
                           CreateTestPsstRule());
  }

  base::MockCallback<PsstTabWebContentsObserver::InjectScriptCallback>&
  inject_script_callback() {
    return inject_script_callback_;
  }

  base::MockCallback<PsstTabWebContentsObserver::InjectScriptAsyncCallback>&
  inject_async_script_callback() {
    return inject_async_script_callback_;
  }

  // Sets up an expectation that `user_script` is injected. Production code
  // always prepends a countryId params block to the user script before
  // injecting it (see PsstTabWebContentsObserver::InsertUserScript), so this
  // wraps `user_script` the same way tests don't need to know about that
  // detail.
  auto& ExpectUserScriptInjected(const std::string& user_script) {
    return EXPECT_CALL(inject_script_callback_,
                       Run(WithCountryIdParams(user_script), _));
  }

  MockUiDelegate& ui_delegate() { return *ui_delegate_; }

  tabs::MockTabInterface& mock_tab_interface() { return mock_tab; }

  PsstSettingsService* psst_settings_service() {
    return psst_settings_service_;
  }

  variations::VariationsService* variations_service() {
    return variations_service_.get();
  }

  PsstLogService* log_service() { return log_service_.get(); }

  PsstTabWebContentsObserver* observer() {
    return psst_web_contents_observer_.get();
  }

 protected:
  base::test::ScopedFeatureList feature_list_;

 private:
  raw_ptr<MockUiDelegate> ui_delegate_;
  base::MockCallback<PsstTabWebContentsObserver::InjectScriptCallback>
      inject_script_callback_;
  base::MockCallback<PsstTabWebContentsObserver::InjectScriptAsyncCallback>
      inject_async_script_callback_;
  std::unique_ptr<MockPsstRuleRegistry> rule_registry_;
  // Declared before the observer, which holds a raw pointer to it.
  std::unique_ptr<PsstLogService> log_service_;
  std::unique_ptr<PsstTabWebContentsObserver> psst_web_contents_observer_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  raw_ptr<PsstSettingsService> psst_settings_service_;
  tabs::MockTabInterface mock_tab;
  TestingPrefServiceSimple variations_local_state_;
  metrics::TestEnabledStateProvider enabled_state_provider_{/*consent=*/false,
                                                            /*enabled=*/false};
  std::unique_ptr<metrics::MetricsStateManager> metrics_state_manager_;
  std::unique_ptr<variations::TestVariationsService> variations_service_;
};

class PsstTabWebContentsObserverUnitTest
    : public PsstTabWebContentsObserverUnitTestBase {
 public:
  void SetUp() override {
    feature_list_.InitAndEnableFeature(psst::features::kEnablePsst);
    PsstTabWebContentsObserverUnitTestBase::SetUp();
  }

 protected:
  // Runs a flow on `url_` up to the point where the policy script is in flight
  // and then cancels it, the way clicking Cancel does. Leaves the tab in the
  // state a cancellation leaves behind: nothing pending for the current page,
  // but the logical flow marked as cancelled.
  void StartFlowAndCancelWhilePolicyScriptInFlight() {
    base::RunLoop check_loop;
    EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
        .WillOnce(CheckIfMatchCallback(
            &check_loop, CreateMatchedRule(user_script_, policy_script_,
                                           stored_script_version_)));

    const auto script_result =
        CreateUserScriptResult(user_id_, /*initial_execution=*/true, url_);
    base::test::TestFuture<base::Value> user_script_insert_future;
    ExpectUserScriptInjected(user_script_)
        .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                             script_result.Clone()));

    EXPECT_CALL(ui_delegate(),
                GetPsstWebsiteSettings(url::Origin::Create(url_), user_id_));

    base::test::TestFuture<void> consent_future;
    EXPECT_CALL(ui_delegate(),
                Show(url::Origin::Create(url_),
                     PsstWebsiteSettingsEq(ConsentStatus::kAsk, -1, user_id_,
                                           std::vector<std::string>()),
                     stored_script_version_, _, _))
        .WillOnce(ShowCallback(&consent_future, std::vector<std::string>{"1"}));

    // Holding the result callback keeps the policy script in flight, so the
    // cancellation happens mid-flow.
    PsstTabWebContentsObserver::InsertScriptInPageCallback
        held_policy_script_callback;
    EXPECT_CALL(inject_async_script_callback(),
                Run(WithPsstParams(script_result, policy_script_), _))
        .WillOnce(HoldInsertScriptInPageCallback(&held_policy_script_callback));

    DocumentOnLoadObserver load_observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                               url_);
    load_observer.Wait();

    check_loop.Run();
    ASSERT_EQ(script_result, user_script_insert_future.Take());
    ASSERT_TRUE(consent_future.Wait());
    ASSERT_FALSE(held_policy_script_callback.is_null());

    observer()->CancelInFlightFlow();
  }

  // Drives a flow from the initial navigation through a policy script result
  // whose next_url is `next_url_str`, and returns the URL the tab navigated
  // to as a result, or an empty GURL if it didn't navigate.
  std::optional<GURL> RunPolicyScriptFlowAndGetNavigatedUrl(
      const std::string& next_url_str) {
    base::RunLoop check_loop;
    EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
        .WillOnce(CheckIfMatchCallback(
            &check_loop, CreateMatchedRule(user_script_, policy_script_)));

    auto script_params = base::Value(
        base::DictValue()
            .Set("initial_execution", true)
            .Set("user_id", user_id_)
            .Set("site_name", "example")
            .Set("tasks", base::ListValue().Append(
                              base::DictValue()
                                  .Set("uid", "1")
                                  .Set("url", "https://example1.com")
                                  .Set("description", "settings"))));

    auto policy_script_result = base::Value(
        base::DictValue()
            .Set("next_url", next_url_str)
            .Set("psst", base::DictValue()
                             .Set("progress", 100)
                             .Set("applied_tasks", base::ListValue()))
            .Set("result", true));

    base::test::TestFuture<base::Value> user_script_insert_future;
    ExpectUserScriptInjected(user_script_)
        .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                             script_params.Clone()));

    EXPECT_CALL(ui_delegate(),
                GetPsstWebsiteSettings(url::Origin::Create(url_), user_id_));

    base::test::TestFuture<void> consent_future;
    const std::vector<std::string> expected_uids_to_perform = {"1"};
    EXPECT_CALL(ui_delegate(), Show(url::Origin::Create(url_), _, 1, _, _))
        .WillOnce(ShowCallback(&consent_future, expected_uids_to_perform));

    EXPECT_CALL(ui_delegate(),
                UpdateTasks(100, _, mojom::PsstStatus::kCompleted));

    base::test::TestFuture<base::Value> policy_script_insert_future;
    EXPECT_CALL(inject_async_script_callback(), Run)
        .WillOnce(InsertPolicyScriptInPageCallback(
            &policy_script_insert_future, policy_script_result.Clone()));

    DocumentOnLoadObserver load_observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                               url_);
    load_observer.Wait();

    check_loop.Run();
    EXPECT_TRUE(consent_future.Wait());
    EXPECT_EQ(policy_script_result, policy_script_insert_future.Take());

    auto* pending_entry = web_contents()->GetController().GetPendingEntry();
    return pending_entry ? std::optional<GURL>(pending_entry->GetURL())
                         : std::nullopt;
  }

  const std::string user_script_ = "user";
  const std::string policy_script_ = "policy";
  const GURL url_ = GURL("https://example1.com");
  const std::string user_id_ = "unique_user_id";
  const int stored_script_version_ = 1;
  const int current_script_version_ = 2;
};

TEST_F(PsstTabWebContentsObserverUnitTest, CreateForRegularBrowserContext) {
  // The fixture's tab already has an observer, and a tab holds only one.
  tabs::MockTabInterface tab;
  ON_CALL(tab, GetContents()).WillByDefault(testing::Return(web_contents()));
  EXPECT_NE(
      PsstTabWebContentsObserver::MaybeCreate(
          tab, browser_context(), std::make_unique<MockUiDelegate>(),
          psst_settings_service(), variations_service(), log_service(), 2),
      nullptr);
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       DontCreateForIncognitoBrowserContext) {
  TestingProfile profile;
  auto* otr_profile = profile.GetPrimaryOTRProfile(/*create_if_needed=*/true);
  auto site_instance = content::SiteInstance::Create(otr_profile);
  auto web_contents = content::WebContentsTester::CreateTestWebContents(
      otr_profile, site_instance);

  EXPECT_EQ(PsstTabWebContentsObserver::MaybeCreate(
                mock_tab_interface(), otr_profile,
                std::make_unique<MockUiDelegate>(), psst_settings_service(),
                variations_service(), /*log_service=*/nullptr, 2),
            nullptr);
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       ShouldNotProcessRestoredNavigationEntry) {
  content::NavigationController& controller = web_contents()->GetController();
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch).Times(0);

  std::unique_ptr<content::NavigationEntry> restored_entry =
      content::NavigationEntry::Create();
  restored_entry->SetURL(url_);
  restored_entry->SetTitle(u"Restored Page");

  std::vector<std::unique_ptr<content::NavigationEntry>> entries;
  entries.push_back(std::move(restored_entry));

  DocumentOnLoadObserver observer(web_contents());
  controller.Restore(0 /* selected_index */, content::RestoreType::kRestored,
                     &entries);

  controller.LoadIfNecessary();

  auto navigation_simulator =
      content::NavigationSimulator::CreateFromPending(controller);
  navigation_simulator->Commit();
  observer.Wait();
}

TEST_F(PsstTabWebContentsObserverUnitTest, ShouldOnlyProcessHttpOrHttps) {
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(_, _, _)).Times(0);
  {
    DocumentOnLoadObserver observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(
        web_contents(), GURL("chrome://flags"));
    observer.Wait();
  }
  {
    DocumentOnLoadObserver observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(
        web_contents(), GURL("about:blank"));
    observer.Wait();
  }
  {
    DocumentOnLoadObserver observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(
        web_contents(), GURL("file:///somepath"));
    observer.Wait();
  }
  {
    DocumentOnLoadObserver observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(
        web_contents(), GURL("ftp://example.com"));
    observer.Wait();
  }
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       ShouldProcessMultipleMainFrameNavigations) {
  const std::string first_nav_user_script = "user1";
  const GURL first_navigation_url("https://example1.com");

  base::RunLoop first_nav_check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(first_navigation_url, _, _))
      .WillOnce(CheckIfMatchCallback(
          &first_nav_check_loop,
          CreateMatchedRule(first_nav_user_script, policy_script_)));

  // Called twice, once for each navigation, with Failed status as user script
  // result is empty in both cases
  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kFailed))
      .Times(2);

  base::test::TestFuture<base::Value> first_nav_user_script_insert_future;
  ExpectUserScriptInjected(first_nav_user_script)
      .WillOnce(InsertScriptInPageCallback(&first_nav_user_script_insert_future,
                                           base::Value()));

  DocumentOnLoadObserver first_nav_observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), first_navigation_url);
  first_nav_observer.Wait();

  first_nav_check_loop.Run();
  EXPECT_EQ(base::Value(), first_nav_user_script_insert_future.Take());

  const std::string second_nav_user_script = "user2";
  const GURL second_navigation_url("https://example2.com");
  base::RunLoop second_nav_check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(second_navigation_url, _, _))
      .WillOnce(CheckIfMatchCallback(
          &second_nav_check_loop,
          CreateMatchedRule(second_nav_user_script, policy_script_)));

  base::test::TestFuture<base::Value> second_nav_user_script_insert_future;
  ExpectUserScriptInjected(second_nav_user_script)
      .WillOnce(InsertScriptInPageCallback(
          &second_nav_user_script_insert_future, base::Value()));
  EXPECT_CALL(inject_script_callback(), Run(policy_script_, _)).Times(0);

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), second_navigation_url);
  observer.Wait();

  second_nav_check_loop.Run();
  EXPECT_EQ(base::Value(), second_nav_user_script_insert_future.Take());
}

// The user script runs asynchronously in the renderer, so its result can come
// back after the user has already navigated elsewhere. The result must be
// dropped: no UI update and no policy script injection into the new page.
TEST_F(PsstTabWebContentsObserverUnitTest,
       UserScriptResultArrivingAfterNavigationIsDropped) {
  const GURL second_navigation_url("https://example2.com");

  base::RunLoop first_nav_check_loop;
  base::RunLoop second_nav_check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &first_nav_check_loop,
          CreateMatchedRule(user_script_, policy_script_)));
  // The second page has no matching rule, so it starts no flow of its own and
  // anything observed afterwards can only come from the stale first flow.
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(second_navigation_url, _, _))
      .WillOnce(CheckIfMatchNoRuleFoundCallback(&second_nav_check_loop));

  // Hold the user script result until after the second navigation commits.
  PsstTabWebContentsObserver::InsertScriptInPageCallback
      held_user_script_callback;
  ExpectUserScriptInjected(user_script_)
      .WillOnce(HoldInsertScriptInPageCallback(&held_user_script_callback));

  // The stale result must not reach the UI or trigger the policy script.
  EXPECT_CALL(ui_delegate(), GetPsstWebsiteSettings).Times(0);
  EXPECT_CALL(ui_delegate(), Show).Times(0);
  // Called one to hide the PST icon if visible
  EXPECT_CALL(ui_delegate(), UpdateTasks).Times(0);
  EXPECT_CALL(ui_delegate(), HideAll).Times(1);
  EXPECT_CALL(inject_async_script_callback(), Run).Times(0);

  {
    DocumentOnLoadObserver observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                               url_);
    observer.Wait();
  }
  first_nav_check_loop.Run();
  ASSERT_FALSE(held_user_script_callback.is_null());

  {
    DocumentOnLoadObserver observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(
        web_contents(), second_navigation_url);
    observer.Wait();
  }
  second_nav_check_loop.Run();

  // A result that would otherwise drive the whole flow: it has a user id and
  // tasks, so on a still-current page it would show the consent dialog and run
  // the policy script.
  std::move(held_user_script_callback)
      .Run(base::Value(
          base::DictValue()
              .Set("initial_execution", true)
              .Set("user_id", user_id_)
              .Set("site_name", "example")
              .Set("tasks", base::ListValue().Append(
                                base::DictValue()
                                    .Set("uid", "1")
                                    .Set("url", url_.spec())
                                    .Set("description", "settings")))));
}

// A back navigation re-commits an already visited entry as a new page, so a
// user script result held from that entry's earlier visit is still stale and
// must be dropped.
TEST_F(PsstTabWebContentsObserverUnitTest,
       UserScriptResultArrivingAfterBackNavigationToSameEntryIsDropped) {
  const GURL second_navigation_url("https://example2.com");

  base::RunLoop first_nav_check_loop;
  base::RunLoop second_nav_check_loop;
  // The back navigation may or may not reach DocumentOnLoadCompleted in the
  // test harness, so no run loop is tied to a rule check for it. What matters
  // for this test is only that the back navigation commits.
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(
          CheckIfMatchCallback(&first_nav_check_loop,
                               CreateMatchedRule(user_script_, policy_script_)))
      .WillRepeatedly(CheckIfMatchWithoutRule());
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(second_navigation_url, _, _))
      .WillOnce(CheckIfMatchNoRuleFoundCallback(&second_nav_check_loop));

  PsstTabWebContentsObserver::InsertScriptInPageCallback
      held_user_script_callback;
  ExpectUserScriptInjected(user_script_)
      .WillOnce(HoldInsertScriptInPageCallback(&held_user_script_callback));

  EXPECT_CALL(ui_delegate(), GetPsstWebsiteSettings).Times(0);
  EXPECT_CALL(ui_delegate(), Show).Times(0);
  // Called one to hide the PST icon if visible
  EXPECT_CALL(ui_delegate(), UpdateTasks).Times(0);
  EXPECT_CALL(ui_delegate(), HideAll).Times(1);
  EXPECT_CALL(inject_async_script_callback(), Run).Times(0);

  {
    DocumentOnLoadObserver observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                               url_);
    observer.Wait();
  }
  first_nav_check_loop.Run();
  ASSERT_FALSE(held_user_script_callback.is_null());

  {
    DocumentOnLoadObserver observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(
        web_contents(), second_navigation_url);
    observer.Wait();
  }
  second_nav_check_loop.Run();

  content::NavigationSimulator::GoBack(web_contents());
  ASSERT_EQ(url_, web_contents()->GetLastCommittedURL());

  std::move(held_user_script_callback)
      .Run(base::Value(
          base::DictValue()
              .Set("initial_execution", true)
              .Set("user_id", user_id_)
              .Set("site_name", "example")
              .Set("tasks", base::ListValue().Append(
                                base::DictValue()
                                    .Set("uid", "1")
                                    .Set("url", url_.spec())
                                    .Set("description", "settings")))));
}

TEST_F(PsstTabWebContentsObserverUnitTest, ShouldProcessRedirectsNavigations) {
  const GURL redirect_target("https://redirect.example1.com/");

  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _)).Times(0);
  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(redirect_target, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_)));

  // Called once, with Failed status as user script result is empty
  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kFailed))
      .Times(1);

  base::test::TestFuture<base::Value> user_script_insert_future;
  auto value = base::Value();
  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           std::move(value)));
  EXPECT_CALL(inject_script_callback(), Run(policy_script_, _)).Times(0);

  DocumentOnLoadObserver observer(web_contents());
  auto simulator = content::NavigationSimulator::CreateBrowserInitiated(
      url_, web_contents());
  simulator->Redirect(redirect_target);
  simulator->Commit();

  observer.Wait();
  check_loop.Run();
  EXPECT_EQ(base::Value(), user_script_insert_future.Take());
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       ShouldNotProcessIfNotPrimaryMainFrame) {
  // first load the main frame so we can create a subframe
  GURL url("https://example.com/");

  // call one for the main frame and then not again
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url, _, _)).Times(1);
  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url);
  observer.Wait();

  // create sub-frame
  auto* main_rfh = web_contents()->GetPrimaryMainFrame();
  auto* child_rfh =
      content::RenderFrameHostTester::For(main_rfh)->AppendChild("subframe");

  // navigate sub-frame
  content::NavigationSimulator::CreateRendererInitiated(
      GURL("https://sub.example.com"), child_rfh)
      ->Commit();
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       ShouldNotProcessIfNavigationNotCommitted) {
  const GURL url("https://example.com");
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url, _, _)).Times(0);
  auto simulator =
      content::NavigationSimulator::CreateBrowserInitiated(url, web_contents());

  // Simulate navigation start but NOT commit
  simulator->Start();
  simulator->Fail(net::ERR_ABORTED);  // Simulates cancel before commit
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       ShouldNotProcessIfSameDocumentNavigation) {
  // should call once for the initial load and then not again
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _)).Times(1);
  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();

  auto sim = content::NavigationSimulator::CreateRendererInitiated(
      GURL(base::JoinString({url_.spec(), "anchor"}, "#")),
      web_contents()->GetPrimaryMainFrame());
  sim->CommitSameDocument();
}

TEST_F(PsstTabWebContentsObserverUnitTest, DefaultPrefEnabledShouldProcess) {
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _)).Times(1);

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();
}

// Verifies the country id reported by the variations service is threaded
// through to the injected user script, ensuring the wiring between
// PsstTabWebContentsObserver and VariationsService is intact.
TEST_F(PsstTabWebContentsObserverUnitTest,
       UserScriptInjectedWithCountryIdFromVariationsService) {
  const std::string country_id = "us";
  base::test::ScopedCommandLine scoped_command_line;
  scoped_command_line.GetProcessCommandLine()->AppendSwitchASCII(
      variations::switches::kVariationsOverrideCountry, country_id);
  ASSERT_EQ(country_id, variations_service()->GetLatestCountry());

  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_)));

  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kFailed))
      .Times(1);

  base::test::TestFuture<base::Value> user_script_insert_future;
  EXPECT_CALL(inject_script_callback(),
              Run(WithCountryIdParams(user_script_, country_id), _))
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           base::Value()));

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();

  check_loop.Run();
  EXPECT_EQ(base::Value(), user_script_insert_future.Take());
}

TEST_F(PsstTabWebContentsObserverUnitTest, PrefDisabledDontProcess) {
  EXPECT_CALL(ui_delegate(), IsPsstEnabled())
      .WillRepeatedly(testing::Return(false));
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _)).Times(0);
  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();
}

TEST_F(PsstTabWebContentsObserverUnitTest, CheckIfMatchReturnsNull) {
  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchFailsCallback(&check_loop));
  EXPECT_CALL(inject_script_callback(), Run).Times(0);

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();

  check_loop.Run();
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       UserScriptReturnsEmptyNoPolicyScript) {
  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_)));
  base::test::TestFuture<base::Value> user_script_insert_future;

  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kFailed))
      .Times(1);

  // User script result is an empty value
  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           base::Value()));
  // No policy script executed
  EXPECT_CALL(inject_script_callback(), Run(policy_script_, _)).Times(0);

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();
  check_loop.Run();
  EXPECT_EQ(base::Value(), user_script_insert_future.Take());
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       UserScriptReturnsDictEmptyPolicyScript) {
  // Policy script is empty
  const std::string policy_script = "";
  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script)));

  // Called once, with Failed status as user script result is empty dictionary
  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kFailed))
      .Times(1);

  base::test::TestFuture<base::Value> user_script_insert_future;

  // User script result is an empty dictionary
  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           base::Value(base::DictValue())));
  // No policy script executed
  EXPECT_CALL(inject_script_callback(), Run(policy_script, _)).Times(0);

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();

  check_loop.Run();
  EXPECT_EQ(base::DictValue(), user_script_insert_future.Take());
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       UserScriptNotReturnUserNoPolicyScript) {
  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_)));
  base::test::TestFuture<base::Value> user_script_insert_future;

  // Called once, with Failed status as user script result is empty dictionary
  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kFailed))
      .Times(1);

  // User script result is an empty dictionary
  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           base::Value(base::DictValue())));
  // No policy script executed
  EXPECT_CALL(inject_script_callback(), Run(policy_script_, _)).Times(0);

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();

  check_loop.Run();
  EXPECT_EQ(base::DictValue(), user_script_insert_future.Take());
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       UserScriptReturnsUserHasPolicyScript) {
  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_)));
  base::test::TestFuture<base::Value> user_script_insert_future;
  base::test::TestFuture<void> user_accept_psst_settings_future;
  base::test::TestFuture<base::Value> policy_script_insert_future;

  // User script result is an dictionary, and user key is not empty
  auto script_params = base::Value(
      base::DictValue()
          .Set("initial_execution", true)
          .Set("user_id", user_id_)
          .Set("site_name", "example")
          .Set("tasks",
               base::ListValue().Append(base::DictValue()
                                            .Set("uid", "1")
                                            .Set("url", "https://example1.com")
                                            .Set("description", "settings"))));

  // Policy script result is a dictionary, but it is not deserializable
  auto policy_script_result = base::Value(
      base::DictValue()
          .Set("next_url", "https://example2.com")
          .Set("psst", base::DictValue()
                           .Set("progress", 100)
                           .Set("applied_tasks",
                                base::ListValue().Append(
                                    base::DictValue()
                                        .Set("uid", "1")
                                        .Set("url", "https://example1.com")
                                        .Set("description", "settings"))))
          .Set("result", true));

  // Call UI delegate method once (Failed state) as policy_script_result
  // is not deserializable
  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kCompleted))
      .Times(1);

  EXPECT_CALL(ui_delegate(),
              GetPsstWebsiteSettings(url::Origin::Create(url_), user_id_));

  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           script_params.Clone()));

  const std::vector<std::string> expected_uids_to_perform = {"1"};
  EXPECT_CALL(ui_delegate(),
              Show(url::Origin::Create(url_),
                   PsstWebsiteSettingsEq(ConsentStatus::kAsk, -1, user_id_,
                                         std::vector<std::string>()),
                   1, _, _))
      .WillOnce(ShowCallback(&user_accept_psst_settings_future,
                             expected_uids_to_perform));

  const auto script_with_parameters = base::StrCat(
      {"window.__bravePsstParams = ",
       base::WriteJsonWithOptions(script_params.Clone(),
                                  base::JSONWriter::OPTIONS_PRETTY_PRINT)
           .value(),
       ";\n", policy_script_});

  // Policy script executed, parameters added
  EXPECT_CALL(inject_async_script_callback(), Run(script_with_parameters, _))
      .WillOnce(InsertPolicyScriptInPageCallback(&policy_script_insert_future,
                                                 policy_script_result.Clone()));

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();

  check_loop.Run();
  EXPECT_EQ(script_params, user_script_insert_future.Take());
  EXPECT_TRUE(user_accept_psst_settings_future.Wait());
  EXPECT_EQ(policy_script_result, policy_script_insert_future.Take());
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       UserScriptReturnsWrongUserIdNoPolicyScript) {
  struct {
    std::string test_name;
    base::Value user_script_result;
  } test_cases[] = {
      {"user_script_doesn't_return_user_id_key",
       base::Value(base::DictValue())},
      {"user_script_returns_empty_user_id",
       base::Value(base::DictValue().Set("user_id", ""))},
      {"user_script_returns_user_key_empty_dict",
       base::Value(base::DictValue().Set("user_id", base::DictValue()))},
  };

  for (const auto& test_case : test_cases) {
    SCOPED_TRACE(test_case.test_name);
    base::RunLoop check_loop;
    EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
        .WillOnce(CheckIfMatchCallback(
            &check_loop, CreateMatchedRule(user_script_, policy_script_)));
    base::test::TestFuture<base::Value> user_script_insert_future;

    // Call UI delegate method once (Failed state) as user_script_result
    // has empty user value
    EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kFailed))
        .Times(1);

    ExpectUserScriptInjected(user_script_)
        .WillOnce(InsertScriptInPageCallback(
            &user_script_insert_future, test_case.user_script_result.Clone()));
    // No policy script executed
    EXPECT_CALL(inject_script_callback(), Run(policy_script_, _)).Times(0);

    DocumentOnLoadObserver observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                               url_);
    observer.Wait();

    check_loop.Run();
    EXPECT_EQ(test_case.user_script_result, user_script_insert_future.Take());
  }
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       UserScriptReturnsUnsupportedDictNoPolicyScriptParams) {
  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_)));

  base::test::TestFuture<base::Value> user_script_insert_future;
  base::test::TestFuture<void> user_accept_psst_settings_future;
  base::test::TestFuture<base::Value> policy_script_insert_future;

  EXPECT_CALL(ui_delegate(),
              GetPsstWebsiteSettings(url::Origin::Create(url_), user_id_));

  // Create a dictionary with unsupported blob storage value
  auto script_params = base::Value(
      base::DictValue()
          .Set("initial_execution", true)
          .Set("user_id", user_id_)
          .Set("tasks",
               base::ListValue().Append(base::DictValue()
                                            .Set("uid", "1")
                                            .Set("url", "https://example1.com")
                                            .Set("description", "settings")))
          .Set("site_name", "example")
          .Set("prop",
               base::Value(base::Value::BlobStorage{0x01, 0x02, 0x03})));
  auto policy_script_result = base::Value();

  // Call UI delegate method once (Failed state) as policy_script_result is
  // empty
  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kFailed))
      .Times(1);

  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           script_params.Clone()));

  const std::vector<std::string> expected_uids_to_perform = {"1"};
  EXPECT_CALL(ui_delegate(),
              Show(url::Origin::Create(url_),
                   PsstWebsiteSettingsEq(ConsentStatus::kAsk, -1, user_id_,
                                         std::vector<std::string>()),
                   1, _, _))
      .WillOnce(ShowCallback(&user_accept_psst_settings_future,
                             expected_uids_to_perform));

  // Policy script executed, parameters not added
  EXPECT_CALL(inject_async_script_callback(), Run(policy_script_, _))
      .WillOnce(InsertPolicyScriptInPageCallback(&policy_script_insert_future,
                                                 policy_script_result.Clone()));

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();

  check_loop.Run();
  EXPECT_EQ(script_params, user_script_insert_future.Take());
  EXPECT_TRUE(user_accept_psst_settings_future.Wait());
  EXPECT_EQ(policy_script_result, policy_script_insert_future.Take());
}

TEST_F(PsstTabWebContentsObserverUnitTest, UiDelegateUpdateTasksCalled) {
  const std::string task_description = "task description";
  const int progress = 50;
  base::RunLoop check_loop;
  base::test::TestFuture<long> progress_future;
  base::test::TestFuture<std::vector<PolicyTask>> applied_tasks_future;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_)));

  // UpdateTasks must be called with correct parameters, as policy script
  // returns valid result
  EXPECT_CALL(ui_delegate(),
              UpdateTasks(progress, _, mojom::PsstStatus::kInProgress))
      .WillOnce([&progress_future, &applied_tasks_future](
                    long progress_value,
                    const std::vector<PolicyTask>& applied_tasks,
                    const mojom::PsstStatus status) {
        std::vector<PolicyTask> tasks;
        std::ranges::for_each(applied_tasks, [&tasks](const PolicyTask& task) {
          tasks.push_back(task.Clone());
        });
        applied_tasks_future.SetValue(std::move(tasks));
        progress_future.SetValue(progress_value);
      });

  base::test::TestFuture<base::Value> user_script_insert_future;
  base::test::TestFuture<void> user_accept_psst_settings_future;
  base::test::TestFuture<base::Value> policy_script_insert_future;

  EXPECT_CALL(ui_delegate(),
              GetPsstWebsiteSettings(url::Origin::Create(url_), user_id_));

  // Create a user script return value
  auto script_params = base::Value(
      base::DictValue()
          .Set("initial_execution", true)
          .Set("user_id", user_id_)
          .Set("tasks",
               base::ListValue().Append(base::DictValue()
                                            .Set("uid", "1")
                                            .Set("url", "https://example1.com")
                                            .Set("description", "settings")))
          .Set("site_name", "example"));

  // prepare return value for policy script (status should be STARTED)
  auto policy_script_result = base::Value(
      base::DictValue()
          .Set("next_url", "https://example2.com")
          .Set("psst", base::DictValue()
                           .Set("progress", progress)
                           .Set("applied_tasks",
                                base::ListValue().Append(
                                    base::DictValue()
                                        .Set("uid", "1")
                                        .Set("url", url_.spec())
                                        .Set("description", task_description))))
          .Set("result", true));

  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           script_params.Clone()));

  const std::vector<std::string> expected_uids_to_perform = {"1"};
  EXPECT_CALL(ui_delegate(),
              Show(url::Origin::Create(url_),
                   PsstWebsiteSettingsEq(ConsentStatus::kAsk, -1, user_id_,
                                         std::vector<std::string>()),
                   1, _, _))
      .WillOnce(ShowCallback(&user_accept_psst_settings_future,
                             expected_uids_to_perform));

  const auto policy_script_with_parameters = base::StrCat(
      {"window.__bravePsstParams = ",
       base::WriteJsonWithOptions(script_params.Clone(),
                                  base::JSONWriter::OPTIONS_PRETTY_PRINT)
           .value(),
       ";\n", policy_script_});
  // Policy script executed, parameters added
  EXPECT_CALL(inject_async_script_callback(),
              Run(policy_script_with_parameters, _))
      .WillOnce(InsertPolicyScriptInPageCallback(&policy_script_insert_future,
                                                 policy_script_result.Clone()));

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();

  check_loop.Run();
  EXPECT_EQ(script_params, user_script_insert_future.Take());
  EXPECT_TRUE(user_accept_psst_settings_future.Wait());
  EXPECT_EQ(policy_script_result, policy_script_insert_future.Take());
  EXPECT_EQ(progress, progress_future.Take());

  const auto& applied_tasks = applied_tasks_future.Take();
  ASSERT_EQ(1u, applied_tasks.size());
  EXPECT_EQ(url_.spec(), applied_tasks[0].url);
  EXPECT_EQ(task_description, applied_tasks[0].description);
}

TEST_F(PsstTabWebContentsObserverUnitTest,
       UiDelegateUpdateTasksCalledAsUserScriptTimeout) {
  const std::string task_description = "task description";
  const int progress = 100;
  base::RunLoop check_loop;
  base::test::TestFuture<long> progress_future;
  base::test::TestFuture<std::vector<PolicyTask>> applied_tasks_future;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_)));

  // UpdateTasks must be called with in case of timeout failure, to indicate
  // that the complete workflow has ended with error.
  EXPECT_CALL(ui_delegate(),
              UpdateTasks(progress, _, mojom::PsstStatus::kFailed))
      .WillOnce([&progress_future, &applied_tasks_future](
                    long progress_value,
                    const std::vector<PolicyTask>& applied_tasks,
                    const mojom::PsstStatus status) {
        std::vector<PolicyTask> tasks;
        std::ranges::for_each(applied_tasks, [&tasks](const PolicyTask& task) {
          tasks.push_back(task.Clone());
        });
        applied_tasks_future.SetValue(std::move(tasks));
        progress_future.SetValue(progress_value);
      });

  base::test::TestFuture<base::Value> user_script_insert_future;

  // Create a user script return value
  auto script_params = base::Value(base::DictValue().Set("user_id", "value"));

  // User script's callback is delayed, causing the flow to fail
  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageDelayedCallback(
          &user_script_insert_future, task_environment(),
          kScriptTimeout.InSeconds() + 1, script_params.Clone()));

  // No policy script executed
  EXPECT_CALL(inject_script_callback(), Run(policy_script_, _)).Times(0);

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();
  check_loop.Run();
  EXPECT_EQ(script_params, user_script_insert_future.Take());
  EXPECT_EQ(progress, progress_future.Take());
  EXPECT_TRUE(applied_tasks_future.Take().empty());
  // TODO(https://github.com/brave/brave-browser/issues/49317) We need to check
  // that script result callbacks are not in queue
}
TEST_F(PsstTabWebContentsObserverUnitTest,
       ShowDialogAgainWhenScriptVersionChanged) {
  const std::vector<std::string> stored_uids_to_perform = {"1"};

  PsstWebsiteSettings settings;
  settings.consent_status = ConsentStatus::kAllow;
  settings.script_version = stored_script_version_;
  settings.user_id = user_id_;
  settings.uids_to_perform = stored_uids_to_perform;

  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_,
                                         current_script_version_)));

  base::test::TestFuture<base::Value> user_script_insert_future;
  base::test::TestFuture<void> user_accept_psst_settings_future;
  base::test::TestFuture<base::Value> policy_script_insert_future;

  // User already accepted the consent dialog previously (consent_status is
  // kAllow) and this is not the initial run (initial_execution is false), but
  // the stored PSST settings were recorded for an older script version than
  // the one that matched this navigation. The dialog must be shown again in
  // this case, instead of silently reusing the stale consent.
  auto script_params = base::Value(
      base::DictValue()
          .Set("initial_execution", false)
          .Set("user_id", user_id_)
          .Set("site_name", "example")
          .Set("tasks",
               base::ListValue().Append(base::DictValue()
                                            .Set("uid", "1")
                                            .Set("url", "https://example1.com")
                                            .Set("description", "settings"))));

  EXPECT_CALL(ui_delegate(),
              GetPsstWebsiteSettings(url::Origin::Create(url_), user_id_))
      .WillOnce([&settings](const url::Origin&, const std::string&) {
        return settings.Clone();
      });

  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           script_params.Clone()));

  // The dialog must be shown again since the stored script_version doesn't
  // match the current rule's version, even though consent_status is kAllow
  // and this isn't the initial run.
  EXPECT_CALL(ui_delegate(),
              Show(url::Origin::Create(url_),
                   PsstWebsiteSettingsEq(
                       settings.consent_status, settings.script_version,
                       settings.user_id, settings.uids_to_perform),
                   current_script_version_, _, _))
      .WillOnce(ShowCallback(&user_accept_psst_settings_future,
                             stored_uids_to_perform));

  // The policy script always runs with initial_execution set to true, since
  // it is reached via the consent dialog's accept callback, regardless of
  // what the user script itself reported.
  auto expected_policy_params = script_params.Clone();
  expected_policy_params.GetDict().Set("initial_execution", true);
  const auto script_with_parameters = base::StrCat(
      {"window.__bravePsstParams = ",
       base::WriteJsonWithOptions(expected_policy_params,
                                  base::JSONWriter::OPTIONS_PRETTY_PRINT)
           .value(),
       ";\n", policy_script_});

  auto policy_script_result = base::Value(base::DictValue().Set(
      "psst",
      base::DictValue()
          .Set("progress", 100)
          .Set("applied_tasks",
               base::ListValue().Append(base::DictValue()
                                            .Set("uid", "1")
                                            .Set("url", "https://example1.com")
                                            .Set("description", "settings")))));

  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kCompleted))
      .Times(1);

  // Policy script executed, parameters added
  EXPECT_CALL(inject_async_script_callback(), Run(script_with_parameters, _))
      .WillOnce(InsertPolicyScriptInPageCallback(&policy_script_insert_future,
                                                 policy_script_result.Clone()));

  DocumentOnLoadObserver observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  observer.Wait();

  check_loop.Run();
  EXPECT_EQ(script_params, user_script_insert_future.Take());
  EXPECT_TRUE(user_accept_psst_settings_future.Wait());
  EXPECT_EQ(policy_script_result, policy_script_insert_future.Take());
}

// Clicking Cancel while the flow is running calls CancelInFlightFlow()
// (see PsstUiDesktopPresenter::PsstUiDesktopDelegate::CancelInFlightFlow).
// Once called, a policy script result that arrives afterwards - simulating a
// script that was already in flight when the user cancelled - must be
// dropped: no UI update and no navigation to the URL it reports.
TEST_F(PsstTabWebContentsObserverUnitTest,
       CancelInFlightFlowDropsPendingPolicyScriptResult) {
  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(url_, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop, CreateMatchedRule(user_script_, policy_script_)));

  base::test::TestFuture<base::Value> user_script_insert_future;
  base::test::TestFuture<void> user_accept_psst_settings_future;

  EXPECT_CALL(ui_delegate(),
              GetPsstWebsiteSettings(url::Origin::Create(url_), user_id_));

  auto script_params = base::Value(
      base::DictValue()
          .Set("initial_execution", true)
          .Set("user_id", user_id_)
          .Set("site_name", "example")
          .Set("tasks",
               base::ListValue().Append(base::DictValue()
                                            .Set("uid", "1")
                                            .Set("url", "https://example1.com")
                                            .Set("description", "settings"))));

  ExpectUserScriptInjected(user_script_)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           script_params.Clone()));

  const std::vector<std::string> expected_uids_to_perform = {"1"};
  EXPECT_CALL(ui_delegate(),
              Show(url::Origin::Create(url_),
                   PsstWebsiteSettingsEq(ConsentStatus::kAsk, -1, user_id_,
                                         std::vector<std::string>()),
                   1, _, _))
      .WillOnce(ShowCallback(&user_accept_psst_settings_future,
                             expected_uids_to_perform));

  // Hold the policy script's result callback instead of running it, so the
  // test controls exactly when - if ever - it is invoked.
  PsstTabWebContentsObserver::InsertScriptInPageCallback
      held_policy_script_callback;
  EXPECT_CALL(inject_async_script_callback(), Run)
      .WillOnce(HoldInsertScriptInPageCallback(&held_policy_script_callback));

  DocumentOnLoadObserver load_observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             url_);
  load_observer.Wait();

  check_loop.Run();
  EXPECT_EQ(script_params, user_script_insert_future.Take());
  // The consent dialog was accepted, which starts the policy script.
  EXPECT_TRUE(user_accept_psst_settings_future.Wait());
  ASSERT_FALSE(held_policy_script_callback.is_null());

  // The user clicks Cancel while the policy script is still in flight.
  observer()->CancelInFlightFlow();

  // A result that would otherwise report completion and navigate the tab to
  // `next_url` must be dropped instead, since the flow was cancelled.
  EXPECT_CALL(ui_delegate(), UpdateTasks).Times(0);
  const GURL next_url("https://example2.com");
  std::move(held_policy_script_callback)
      .Run(base::Value(
          base::DictValue()
              .Set("next_url", next_url.spec())
              .Set("psst",
                   base::DictValue()
                       .Set("progress", 100)
                       .Set("applied_tasks",
                            base::ListValue().Append(
                                base::DictValue()
                                    .Set("uid", "1")
                                    .Set("url", url_.spec())
                                    .Set("description", "settings"))))));

  EXPECT_EQ(url_, web_contents()->GetLastCommittedURL());
}

// The cancellation outlives the page it happened on: once a new page commits,
// a user script result that only continues the cancelled logical flow
// (initial_execution is false) must not resume it.
TEST_F(PsstTabWebContentsObserverUnitTest,
       CancelInFlightFlowDropsLogicalFlowContinuationOnNextPage) {
  ASSERT_NO_FATAL_FAILURE(StartFlowAndCancelWhilePolicyScriptInFlight());

  const GURL continuation_url("https://example1.com/next");
  const std::string continuation_user_script = "user_continuation";

  base::RunLoop check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(continuation_url, _, _))
      .WillOnce(CheckIfMatchCallback(
          &check_loop,
          CreateMatchedRule(continuation_user_script, policy_script_,
                            stored_script_version_)));

  const auto continuation_script_result = CreateUserScriptResult(
      user_id_, /*initial_execution=*/false, continuation_url);
  base::test::TestFuture<base::Value> user_script_insert_future;
  ExpectUserScriptInjected(continuation_user_script)
      .WillOnce(InsertScriptInPageCallback(&user_script_insert_future,
                                           continuation_script_result.Clone()));

  EXPECT_CALL(
      ui_delegate(),
      GetPsstWebsiteSettings(url::Origin::Create(continuation_url), user_id_));

  // The continuation must be dropped: no dialog, no policy script and no UI
  // update on the new page.
  EXPECT_CALL(ui_delegate(), Show).Times(0);
  EXPECT_CALL(ui_delegate(), UpdateTasks).Times(0);
  EXPECT_CALL(inject_async_script_callback(), Run).Times(0);

  DocumentOnLoadObserver load_observer(web_contents());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             continuation_url);
  load_observer.Wait();

  check_loop.Run();
  EXPECT_EQ(continuation_script_result, user_script_insert_future.Take());
}

// The cancellation is remembered for the whole tab lifetime, so it has to be
// released again when a new logical flow starts (a user script result with
// initial_execution set) - a cancellation left in place would silently disable
// PSST on the tab for good. The restarted flow must also survive into its
// continuation on the page after it, which only happens if the cancellation was
// really released instead of just bypassed by the initial run.
TEST_F(PsstTabWebContentsObserverUnitTest,
       CancelledFlowRestartsOnInitialUserScriptResult) {
  ASSERT_NO_FATAL_FAILURE(StartFlowAndCancelWhilePolicyScriptInFlight());

  const GURL restarted_url("https://example1.com/restarted");
  const GURL continuation_url("https://example1.com/next");
  const std::string restarted_user_script = "user_restarted";
  const std::string continuation_user_script = "user_continuation";

  base::RunLoop restarted_check_loop;
  base::RunLoop continuation_check_loop;
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(restarted_url, _, _))
      .WillOnce(CheckIfMatchCallback(
          &restarted_check_loop,
          CreateMatchedRule(restarted_user_script, policy_script_,
                            stored_script_version_)));
  EXPECT_CALL(psst_rule_registry(), CheckIfMatch(continuation_url, _, _))
      .WillOnce(CheckIfMatchCallback(
          &continuation_check_loop,
          CreateMatchedRule(continuation_user_script, policy_script_,
                            stored_script_version_)));

  // The consent accepted before the cancellation is stored, so the continuation
  // page runs without showing the dialog again.
  PsstWebsiteSettings stored_settings;
  stored_settings.consent_status = ConsentStatus::kAllow;
  stored_settings.script_version = stored_script_version_;
  stored_settings.user_id = user_id_;
  stored_settings.uids_to_perform = {"1"};
  EXPECT_CALL(ui_delegate(),
              GetPsstWebsiteSettings(url::Origin::Create(url_), user_id_))
      .Times(2)
      .WillRepeatedly(
          [&stored_settings](const url::Origin&, const std::string&) {
            return stored_settings.Clone();
          });

  const auto restarted_script_result = CreateUserScriptResult(
      user_id_, /*initial_execution=*/true, restarted_url);
  base::test::TestFuture<base::Value> restarted_user_script_future;
  ExpectUserScriptInjected(restarted_user_script)
      .WillOnce(InsertScriptInPageCallback(&restarted_user_script_future,
                                           restarted_script_result.Clone()));

  const auto continuation_script_result = CreateUserScriptResult(
      user_id_, /*initial_execution=*/false, continuation_url);
  base::test::TestFuture<base::Value> continuation_user_script_future;
  ExpectUserScriptInjected(continuation_user_script)
      .WillOnce(InsertScriptInPageCallback(&continuation_user_script_future,
                                           continuation_script_result.Clone()));

  // The restarted flow starts over, so it asks for consent again.
  base::test::TestFuture<void> consent_future;
  EXPECT_CALL(
      ui_delegate(),
      Show(url::Origin::Create(restarted_url),
           PsstWebsiteSettingsEq(ConsentStatus::kAllow, stored_script_version_,
                                 user_id_, stored_settings.uids_to_perform),
           stored_script_version_, _, _))
      .WillOnce(ShowCallback(&consent_future, stored_settings.uids_to_perform));

  // Both policy scripts run: the restarted flow works on the page that started
  // it, and keeps working on the page that continues it.
  base::test::TestFuture<base::Value> restarted_policy_script_future;
  EXPECT_CALL(inject_async_script_callback(),
              Run(WithPsstParams(restarted_script_result, policy_script_), _))
      .WillOnce(InsertPolicyScriptInPageCallback(
          &restarted_policy_script_future,
          base::Value(base::DictValue().Set(
              "psst", base::DictValue()
                          .Set("progress", 50)
                          .Set("applied_tasks",
                               base::ListValue().Append(
                                   base::DictValue()
                                       .Set("uid", "1")
                                       .Set("url", restarted_url.spec())
                                       .Set("description", "settings")))))));
  EXPECT_CALL(ui_delegate(), UpdateTasks(50, _, mojom::PsstStatus::kInProgress))
      .Times(1);

  base::test::TestFuture<base::Value> continuation_policy_script_future;
  EXPECT_CALL(
      inject_async_script_callback(),
      Run(WithPsstParams(continuation_script_result, policy_script_), _))
      .WillOnce(InsertPolicyScriptInPageCallback(
          &continuation_policy_script_future,
          base::Value(base::DictValue().Set(
              "psst", base::DictValue()
                          .Set("progress", 100)
                          .Set("applied_tasks",
                               base::ListValue().Append(
                                   base::DictValue()
                                       .Set("uid", "1")
                                       .Set("url", continuation_url.spec())
                                       .Set("description", "settings")))))));
  EXPECT_CALL(ui_delegate(), UpdateTasks(100, _, mojom::PsstStatus::kCompleted))
      .Times(1);

  {
    DocumentOnLoadObserver load_observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                               restarted_url);
    load_observer.Wait();
  }
  restarted_check_loop.Run();
  EXPECT_EQ(restarted_script_result, restarted_user_script_future.Take());
  EXPECT_TRUE(consent_future.Wait());
  // The scripts run inline here, so the flow either reached the policy script
  // by now or was dropped on the way - waiting for it would only hang.
  EXPECT_TRUE(restarted_policy_script_future.IsReady());

  {
    DocumentOnLoadObserver load_observer(web_contents());
    content::NavigationSimulator::NavigateAndCommitFromBrowser(
        web_contents(), continuation_url);
    load_observer.Wait();
  }
  continuation_check_loop.Run();
  EXPECT_EQ(continuation_script_result, continuation_user_script_future.Take());
  EXPECT_TRUE(continuation_policy_script_future.IsReady());
}

TEST_F(PsstTabWebContentsObserverUnitTest, PolicyScriptNextUrlValidation) {
  // "example2.com" is covered by the test rule's include patterns, so a
  // same-site-family next_url must still be followed.
  const GURL next_url("https://example2.com/next");
  auto result = RunPolicyScriptFlowAndGetNavigatedUrl(next_url.spec());
  ASSERT_TRUE(result);
  EXPECT_EQ(next_url, result.value());

  // "attacker.com" is not covered by any pattern in the matched rule
  ASSERT_FALSE(RunPolicyScriptFlowAndGetNavigatedUrl("https://attacker.com/"));

  // A page running Psst must not be able to redirect to a brave://
  // URL (or any other non-https scheme).
  ASSERT_FALSE(RunPolicyScriptFlowAndGetNavigatedUrl("brave://settings"));
  ASSERT_FALSE(RunPolicyScriptFlowAndGetNavigatedUrl("chrome://settings"));
}

class PsstTabWebContentsObserverFeatureDisabledUnitTest
    : public PsstTabWebContentsObserverUnitTestBase {
 public:
  void SetUp() override {
    feature_list_.InitAndDisableFeature(psst::features::kEnablePsst);
    PsstTabWebContentsObserverUnitTestBase::SetUp();
  }
};

TEST_F(PsstTabWebContentsObserverFeatureDisabledUnitTest, DontCreate) {
  EXPECT_EQ(PsstTabWebContentsObserver::MaybeCreate(
                mock_tab_interface(), browser_context(),
                std::make_unique<MockUiDelegate>(), psst_settings_service(),
                variations_service(), /*log_service=*/nullptr, 2),
            nullptr);
}

}  // namespace psst

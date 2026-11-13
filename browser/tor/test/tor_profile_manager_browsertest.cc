/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/tor/tor_profile_manager.h"

#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/test/bind.h"
#include "base/test/scoped_command_line.h"
#include "base/threading/thread_restrictions.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/tor/tor_profile_service_factory.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/constants/brave_switches.h"
#include "brave/components/tor/mock_tor_launcher_factory.h"
#include "brave/components/tor/tor_launcher_observer.h"
#include "brave/components/tor/tor_profile_service.h"
#include "brave/components/tor/tor_profile_service_impl.h"
#include "build/build_config.h"
#include "build/config/linux/dbus/buildflags.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/net/profile_network_context_service.h"
#include "chrome/browser/net/profile_network_context_service_factory.h"
#include "chrome/browser/net/profile_network_context_service_test_utils.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/test/base/chrome_test_path_utils.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/bookmarks/test/bookmark_test_helpers.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/buildflags/buildflags.h"
#include "services/cert_verifier/public/mojom/cert_verifier_service_factory.mojom.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "services/network/test/test_url_loader_factory.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/browser/brave_ads/ads_service_factory.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/browser/brave_rewards/rewards_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_EXTENSIONS)
#include "chrome/browser/extensions/extension_browsertest.h"
#include "extensions/browser/api/cookies/cookies_api.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_util.h"
#include "extensions/browser/unloaded_extension_reason.h"
#include "extensions/common/extension_id.h"
#endif

namespace {

BrowserWindowInterface* SwitchToTorProfile(Profile* parent_profile,
                                           TorLauncherFactory* factory,
                                           size_t current_profile_num = 1,
                                           const GURL& url = GURL()) {
  BrowserWindowInterface* tor_browser = TorProfileManager::SwitchToTorProfile(
      parent_profile, url, url::Origin::Create(url));
  if (!tor_browser) {
    ADD_FAILURE() << "SwitchToTorProfile returned no browser";
    return nullptr;
  }
  tor::TorProfileService* service =
      TorProfileServiceFactory::GetForContext(tor_browser->GetProfile());
  service->SetTorLauncherFactoryForTest(factory);

  EXPECT_EQ(current_profile_num + 1,
            GlobalBrowserCollection::GetInstance()->GetSize());
  return tor_browser;
}

#if !BUILDFLAG(IS_MAC)
size_t GetTabbedBrowserCount(Profile* profile) {
  size_t tabbed_browser_count = 0;
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&tabbed_browser_count](BrowserWindowInterface* browser) {
        if (browser->GetType() == BrowserWindowInterface::Type::TYPE_NORMAL) {
          tabbed_browser_count++;
        }
        return true;
      });
  return tabbed_browser_count;
}
#endif

}  // namespace

class TorProfileManagerTest : public InProcessBrowserTest {
 public:
  TorProfileManagerTest() = default;

  void SetScriptSetting(HostContentSettingsMap* content_settings,
                        const ContentSettingsPattern& primary_pattern,
                        ContentSetting setting) {
    content_settings->SetContentSettingCustomScope(
        primary_pattern, ContentSettingsPattern::Wildcard(),
        ContentSettingsType::JAVASCRIPT, setting);
  }

  ContentSetting GetScriptSetting(HostContentSettingsMap* content_settings,
                                  const GURL& primary_url) {
    return content_settings->GetContentSetting(primary_url, GURL(),
                                               ContentSettingsType::JAVASCRIPT);
  }

  MockTorLauncherFactory* GetTorLauncherFactory() {
    return &MockTorLauncherFactory::GetInstance();
  }

  void Relaunch(const base::CommandLine& new_command_line) {
    base::LaunchProcess(new_command_line, base::LaunchOptionsForTest());
  }

  void SetUpBrowserContextKeyedServices(
      content::BrowserContext* context) override {
    TorProfileServiceFactory::GetInstance()->SetTestingFactory(
        context,
        base::BindLambdaForTesting([&](content::BrowserContext* context)
                                       -> std::unique_ptr<KeyedService> {
          CHECK(context->IsTor());
          return std::make_unique<tor::TorProfileServiceImpl>(
              test_url_loader_factory_.GetSafeWeakWrapper(), context,
              g_browser_process->local_state(),
              g_brave_browser_process->tor_client_updater(),
              g_brave_browser_process->tor_pluggable_transport_updater());
        }));
  }

 protected:
  network::TestURLLoaderFactory test_url_loader_factory_;
};

class MockWebContentsDelegate : public content::WebContentsDelegate {
 public:
  MockWebContentsDelegate() {}
  ~MockWebContentsDelegate() override {}

  MOCK_METHOD(void,
              NavigationStateChanged,
              (content::WebContents * web_contents,
               content::InvalidateTypes changed_flags),
              (override));
};

// We don't run this test on Mac because the function GetCommandLineForRelaunch
// isn't defined there.
#if !BUILDFLAG(IS_MAC)
IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, LaunchWithTorUrl) {
  // We should start with one normal window.
  ASSERT_EQ(1u, GetTabbedBrowserCount(browser()->GetProfile()));

  // Run with --tor switch and a URL specified.
  base::FilePath test_file_path = chrome_test_utils::GetTestFilePath(
      base::FilePath(), base::FilePath().AppendASCII("empty.html"));
  base::CommandLine new_command_line(GetCommandLineForRelaunch());
  new_command_line.AppendSwitch(switches::kTor);
  new_command_line.AppendArgPath(test_file_path);

  Relaunch(new_command_line);

  // There should be one normal and one Tor window now.
  Relaunch(new_command_line);
  ui_test_utils::WaitForBrowserToOpen();
  ASSERT_EQ(2u, GlobalBrowserCollection::GetInstance()->GetSize());
  ASSERT_EQ(1u, GetTabbedBrowserCount(browser()->GetProfile()));
}
#endif

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest,
                       SwitchToTorProfileShareBookmarks) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  ASSERT_TRUE(profile_manager);
  Profile* parent_profile = ProfileManager::GetLastUsedProfile();

  // Add a bookmark in parent profile.
  const std::u16string title(u"Test");
  const GURL url1("https://www.test1.com");
  bookmarks::BookmarkModel* parent_bookmark_model =
      BookmarkModelFactory::GetForBrowserContext(parent_profile);
  bookmarks::test::WaitForBookmarkModelToLoad(parent_bookmark_model);
  const bookmarks::BookmarkNode* root =
      parent_bookmark_model->bookmark_bar_node();
  const bookmarks::BookmarkNode* new_node1 =
      parent_bookmark_model->AddURL(root, 0, title, url1);

  BrowserWindowInterface* tor_browser =
      SwitchToTorProfile(parent_profile, GetTorLauncherFactory());
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();
  ASSERT_TRUE(tor_profile->IsTor());
  EXPECT_TRUE(tor_profile->IsOffTheRecord());
  EXPECT_EQ(tor_profile->GetOriginalProfile(), parent_profile);

  // Check if the same node is in Tor profile since we share the bookmark
  // service between Tor profile and its parent profile.
  bookmarks::BookmarkModel* tor_bookmark_model =
      BookmarkModelFactory::GetForBrowserContext(tor_profile);
  bookmarks::test::WaitForBookmarkModelToLoad(tor_bookmark_model);
  EXPECT_EQ(tor_bookmark_model->GetMostRecentlyAddedUserNodeForURL(url1),
            new_node1);

  // Add a new bookmark in parent profile again and check if it would show up
  // in Tor profile.
  const GURL url2("https://www.test2.com");
  const bookmarks::BookmarkNode* new_node2 =
      parent_bookmark_model->AddURL(root, 0, title, url2);
  EXPECT_EQ(tor_bookmark_model->GetMostRecentlyAddedUserNodeForURL(url2),
            new_node2);

  // Add a new bookmark through tor profile and check if it would show up in
  // its parent profile.
  const GURL url3("https://www.test3.com");
  const bookmarks::BookmarkNode* tor_root =
      tor_bookmark_model->bookmark_bar_node();
  const bookmarks::BookmarkNode* new_node3 =
      tor_bookmark_model->AddURL(tor_root, 0, title, url3);
  EXPECT_EQ(parent_bookmark_model->GetMostRecentlyAddedUserNodeForURL(url3),
            new_node3);
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest,
                       SwitchToTorProfileExcludeServices) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  ASSERT_TRUE(profile_manager);
  Profile* parent_profile = ProfileManager::GetLastUsedProfile();

  BrowserWindowInterface* tor_browser =
      SwitchToTorProfile(parent_profile, GetTorLauncherFactory());
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();
  EXPECT_EQ(tor_profile->GetOriginalProfile(), parent_profile);
  ASSERT_TRUE(tor_profile->IsTor());
  EXPECT_TRUE(tor_profile->IsOffTheRecord());

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  EXPECT_EQ(brave_rewards::RewardsServiceFactory::GetForProfile(tor_profile),
            nullptr);
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

#if BUILDFLAG(ENABLE_BRAVE_ADS)
  EXPECT_EQ(brave_ads::AdsServiceFactory::GetForProfile(tor_profile), nullptr);
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

  // Ambient Auth should be disabled
  EXPECT_FALSE(AmbientAuthenticationTestHelper::IsAmbientAuthAllowedForProfile(
      tor_profile));
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, SwitchToTorProfileInheritPrefs) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  ASSERT_TRUE(profile_manager);
  Profile* parent_profile = ProfileManager::GetLastUsedProfile();

  // Set ShowBookmarkBar preference in the parent profile.
  PrefService* parent_prefs = parent_profile->GetPrefs();
  parent_prefs->SetBoolean(bookmarks::prefs::kShowBookmarkBar, true);
  EXPECT_TRUE(parent_prefs->GetBoolean(bookmarks::prefs::kShowBookmarkBar));

  BrowserWindowInterface* tor_browser =
      SwitchToTorProfile(parent_profile, GetTorLauncherFactory());
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();
  ASSERT_TRUE(tor_profile->IsTor());
  EXPECT_TRUE(tor_profile->IsOffTheRecord());
  EXPECT_EQ(tor_profile->GetOriginalProfile(), parent_profile);

  // Check if ShowBookmarkBar preference is the same as Tor's parent profile.
  PrefService* tor_prefs = tor_profile->GetPrefs();
  EXPECT_TRUE(tor_prefs->GetBoolean(bookmarks::prefs::kShowBookmarkBar));

  // Change ShowBookmarkBar pref in parent profile will reflect in Tor profile.
  parent_prefs->SetBoolean(bookmarks::prefs::kShowBookmarkBar, false);
  EXPECT_FALSE(tor_prefs->GetBoolean(bookmarks::prefs::kShowBookmarkBar));
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest,
                       SwitchToTorProfileInheritContentSettings) {
  const GURL brave_url("https://www.brave.com");
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  ASSERT_TRUE(profile_manager);

  Profile* parent_profile = ProfileManager::GetLastUsedProfile();

  HostContentSettingsMap* parent_content_settings =
      HostContentSettingsMapFactory::GetForProfile(parent_profile);
  SetScriptSetting(parent_content_settings, ContentSettingsPattern::Wildcard(),
                   CONTENT_SETTING_BLOCK);

  BrowserWindowInterface* tor_browser =
      SwitchToTorProfile(parent_profile, GetTorLauncherFactory());
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();
  ASSERT_TRUE(tor_profile->IsTor());
  EXPECT_TRUE(tor_profile->IsOffTheRecord());
  EXPECT_EQ(tor_profile->GetOriginalProfile(), parent_profile);

  // Check Tor profile's content settings are inherited from its parent.
  HostContentSettingsMap* tor_content_settings =
      HostContentSettingsMapFactory::GetForProfile(tor_profile);
  ContentSetting setting = GetScriptSetting(tor_content_settings, brave_url);
  EXPECT_EQ(setting, CONTENT_SETTING_BLOCK);

  // Check changes of content settings from the parent profile will reflected
  // in Tor profile when the setting is not set directly in Tor profile.
  SetScriptSetting(parent_content_settings, ContentSettingsPattern::Wildcard(),
                   CONTENT_SETTING_ALLOW);
  setting = GetScriptSetting(tor_content_settings, brave_url);
  EXPECT_EQ(setting, CONTENT_SETTING_ALLOW);

  // Check changes of content settings from the parent profile will not
  // overwrite the one in Tor profile when it is set directly in Tor profile.
  SetScriptSetting(tor_content_settings,
                   ContentSettingsPattern::FromURL(brave_url),
                   CONTENT_SETTING_BLOCK);
  setting = GetScriptSetting(parent_content_settings, brave_url);
  EXPECT_EQ(setting, CONTENT_SETTING_ALLOW);
  setting = GetScriptSetting(tor_content_settings, brave_url);
  EXPECT_EQ(setting, CONTENT_SETTING_BLOCK);
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, CloseLastTorWindow) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  ASSERT_TRUE(profile_manager);

  Profile* parent_profile = ProfileManager::GetLastUsedProfile();
  EXPECT_EQ(GlobalBrowserCollection::GetInstance()->GetSize(), 1u);
  BrowserWindowInterface* tor_browser =
      SwitchToTorProfile(parent_profile, GetTorLauncherFactory());
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();
  EXPECT_EQ(GlobalBrowserCollection::GetInstance()->GetSize(), 2u);
  EXPECT_EQ(GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(),
            1u);
  ASSERT_TRUE(tor_profile->IsTor());
  EXPECT_TRUE(tor_profile->IsOffTheRecord());
  EXPECT_EQ(tor_profile->GetOriginalProfile(), parent_profile);

  testing::Mock::AllowLeak(GetTorLauncherFactory());
  EXPECT_CALL(*GetTorLauncherFactory(), KillTorProcess).Times(1);
  ui_test_utils::BrowserDestroyedObserver observer(tor_browser);
  TorProfileManager::CloseTorProfileWindows(tor_profile);
  observer.Wait();
  EXPECT_EQ(GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(),
            0u);
  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetSize(), 1u);
  EXPECT_FALSE(browser()->GetProfile()->IsTor());
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, CloseAllTorWindows) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  ASSERT_TRUE(profile_manager);

  Profile* parent_profile1 = ProfileManager::GetLastUsedProfile();
  ASSERT_NE(CreateIncognitoBrowser(parent_profile1), nullptr);
  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetSize(), 2u);
  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(),
            1u);

  // Create another profile.
  base::FilePath dest_path = profile_manager->user_data_dir();
  dest_path = dest_path.Append(FILE_PATH_LITERAL("Profile2"));
  Profile* parent_profile2 = nullptr;
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    parent_profile2 = profile_manager->GetProfile(dest_path);
  }
  ASSERT_TRUE(parent_profile2);
  ASSERT_NE(CreateBrowser(parent_profile2), nullptr);
  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetSize(), 3u);

  BrowserWindowInterface* tor_browser1 =
      SwitchToTorProfile(parent_profile1, GetTorLauncherFactory(),
                         GlobalBrowserCollection::GetInstance()->GetSize());
  ASSERT_TRUE(tor_browser1);
  Profile* tor_profile1 = tor_browser1->GetProfile();
  ASSERT_TRUE(tor_profile1->IsTor());
  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetSize(), 4u);
  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(),
            2u);

  BrowserWindowInterface* tor_browser2 =
      SwitchToTorProfile(parent_profile2, GetTorLauncherFactory(),
                         GlobalBrowserCollection::GetInstance()->GetSize());
  ASSERT_TRUE(tor_browser2);
  Profile* tor_profile2 = tor_browser2->GetProfile();
  ASSERT_TRUE(tor_profile2->IsTor());
  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetSize(), 5u);
  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(),
            3u);

  testing::Mock::AllowLeak(GetTorLauncherFactory());
  EXPECT_CALL(*GetTorLauncherFactory(), KillTorProcess).Times(1);

  ui_test_utils::BrowserDestroyedObserver observer1(tor_browser1);
  ui_test_utils::BrowserDestroyedObserver observer2(tor_browser2);
  TorProfileManager::GetInstance().CloseAllTorWindows();
  // We cannot predict the order of which Tor browser get closed first, but
  // both should get closed.
  observer1.Wait();
  observer2.Wait();
  testing::Mock::VerifyAndClearExpectations(GetTorLauncherFactory());

  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(),
            1u);
  // only two regular windows and one private window left
  ASSERT_EQ(GlobalBrowserCollection::GetInstance()->GetSize(), 3u);
  GlobalBrowserCollection::GetInstance()->ForEach(
      [](BrowserWindowInterface* browser) {
        EXPECT_FALSE(browser->GetProfile()->IsTor());
        return true;
      });
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, NavigateToNTP) {
  testing::Mock::AllowLeak(GetTorLauncherFactory());
  for (bool connected : {false, true}) {
    EXPECT_CALL(*GetTorLauncherFactory(), IsTorConnected)
        .WillRepeatedly(testing::Return(connected));
    BrowserWindowInterface* tor_browser =
        SwitchToTorProfile(browser()->GetProfile(), GetTorLauncherFactory());
    ASSERT_TRUE(tor_browser);
    Profile* tor_profile = tor_browser->GetProfile();
    ASSERT_EQ(1, tor_browser->tab_strip_model()->count());
    content::WaitForLoadStop(
        tor_browser->tab_strip_model()->GetActiveWebContents());
    EXPECT_EQ(tor_browser->tab_strip_model()->GetActiveWebContents()->GetURL(),
              chrome::GetNewTabURL(tor_browser));
    ui_test_utils::BrowserDestroyedObserver observer(tor_browser);
    TorProfileManager::CloseTorProfileWindows(tor_profile);
    observer.Wait();
    EXPECT_EQ(
        GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(), 0u);
  }
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, NavigateToURL) {
  testing::Mock::AllowLeak(GetTorLauncherFactory());
  for (bool connected : {false, true}) {
    EXPECT_CALL(*GetTorLauncherFactory(), IsTorConnected)
        .WillRepeatedly(testing::Return(connected));
    const GURL url("https://brave.com");
    BrowserWindowInterface* tor_browser = SwitchToTorProfile(
        browser()->GetProfile(), GetTorLauncherFactory(), 1, url);
    ASSERT_TRUE(tor_browser);
    Profile* tor_profile = tor_browser->GetProfile();
    ASSERT_EQ(1, tor_browser->tab_strip_model()->count());
    content::WaitForLoadStop(
        tor_browser->tab_strip_model()->GetActiveWebContents());
    EXPECT_EQ(tor_browser->tab_strip_model()->GetActiveWebContents()->GetURL(),
              url);
    ui_test_utils::BrowserDestroyedObserver observer(tor_browser);
    TorProfileManager::CloseTorProfileWindows(tor_profile);
    observer.Wait();
    EXPECT_EQ(
        GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(), 0u);
  }
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, NavigateToURLEvents) {
  TorLauncherFactory::SetTorLauncherFactoryForTesting(GetTorLauncherFactory());
  testing::Mock::AllowLeak(GetTorLauncherFactory());
  EXPECT_CALL(*GetTorLauncherFactory(), IsTorConnected)
      .WillRepeatedly(testing::Return(false));
  const GURL url("https://brave.com");
  BrowserWindowInterface* tor_browser = SwitchToTorProfile(
      browser()->GetProfile(), GetTorLauncherFactory(), 1, url);
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();
  ASSERT_EQ(1, tor_browser->tab_strip_model()->count());
  auto* web_contents = tor_browser->tab_strip_model()->GetActiveWebContents();
  testing::NiceMock<MockWebContentsDelegate> delegate;
  EXPECT_CALL(delegate, NavigationStateChanged(testing::_, testing::_))
      .Times(testing::AnyNumber());
  EXPECT_CALL(delegate, NavigationStateChanged(web_contents,
                                               content::INVALIDATE_TYPE_URL))
      .Times(testing::AnyNumber());
  web_contents->SetDelegate(&delegate);

  content::WaitForLoadStop(
      tor_browser->tab_strip_model()->GetActiveWebContents());
  EXPECT_EQ(tor_browser->tab_strip_model()->GetActiveWebContents()->GetURL(),
            url);

  EXPECT_CALL(delegate, NavigationStateChanged(web_contents,
                                               content::INVALIDATE_TYPE_ALL))
      .Times(testing::AnyNumber());
  // Tor connected
  GetTorLauncherFactory()->NotifyObservers(
      base::BindLambdaForTesting([](TorLauncherObserver& observer) {
        observer.OnTorCircuitEstablished(true);
      }));

  EXPECT_CALL(*GetTorLauncherFactory(), KillTorProcess);
  ui_test_utils::BrowserDestroyedObserver observer(tor_browser);
  TorProfileManager::CloseTorProfileWindows(tor_profile);
  observer.Wait();
  EXPECT_EQ(GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(),
            0u);
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, CanShare) {
  testing::Mock::AllowLeak(GetTorLauncherFactory());
  EXPECT_CALL(*GetTorLauncherFactory(), IsTorConnected)
      .WillRepeatedly(testing::Return(true));

  constexpr char kCheckNavigatorShare[] = R"js(
    navigator.canShare ? true : false
  )js";

  BrowserWindowInterface* tor_browser =
      SwitchToTorProfile(browser()->GetProfile(), GetTorLauncherFactory(), 1,
                         GURL("brave://newtab"));
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();

  auto* tor_contents = tor_browser->tab_strip_model()->GetActiveWebContents();
  content::WaitForLoadStop(tor_contents);

  // navigator.share is disabled on Linux.
  constexpr bool kDefaultValue = !BUILDFLAG(IS_LINUX);

  // Disable in Tor windows.
  EXPECT_EQ(false, content::EvalJs(tor_contents, kCheckNavigatorShare));

  auto* regular_contents =
      ui_test_utils::NavigateToURL(browser(), GURL("brave://newtab"));
  // Enabled in regular windows (except Linux, where it is not implemented).
  EXPECT_EQ(kDefaultValue,
            content::EvalJs(regular_contents, kCheckNavigatorShare));

  EXPECT_CALL(*GetTorLauncherFactory(), KillTorProcess);
  ui_test_utils::BrowserDestroyedObserver observer(tor_browser);
  TorProfileManager::CloseTorProfileWindows(tor_profile);
  observer.Wait();
  EXPECT_EQ(GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(),
            0u);
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, CanWebRTC) {
  testing::Mock::AllowLeak(GetTorLauncherFactory());
  EXPECT_CALL(*GetTorLauncherFactory(), IsTorConnected)
      .WillRepeatedly(testing::Return(true));

  constexpr char kCheckWebRTC[] = R"js(
    (function() {
      try {
        const peerConnection = new RTCPeerConnection();
        return !!peerConnection;
      } catch(e) {
        return false;
      }
    })();
  )js";

  BrowserWindowInterface* tor_browser =
      SwitchToTorProfile(browser()->GetProfile(), GetTorLauncherFactory(), 1,
                         GURL("https://brave.com"));
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();

  auto* tor_contents = tor_browser->tab_strip_model()->GetActiveWebContents();
  content::WaitForLoadStop(tor_contents);

  EXPECT_EQ(false, content::EvalJs(tor_contents, kCheckWebRTC));

  // A WebPreferences recompute (e.g. on a theme, contrast or font settings
  // change) must not re-enable RTCPeerConnection.
  tor_contents->OnWebPreferencesChanged();
  EXPECT_TRUE(tor_contents->GetOrCreateWebPreferences().is_tor_window);
  EXPECT_EQ(false, content::EvalJs(tor_contents, kCheckWebRTC));

  auto* regular_contents =
      ui_test_utils::NavigateToURL(browser(), GURL("brave://newtab"));
  EXPECT_EQ(true, content::EvalJs(regular_contents, kCheckWebRTC));

  EXPECT_CALL(*GetTorLauncherFactory(), KillTorProcess);
  ui_test_utils::BrowserDestroyedObserver observer(tor_browser);
  TorProfileManager::CloseTorProfileWindows(tor_profile);
  observer.Wait();
  EXPECT_EQ(GlobalBrowserCollection::GetInstance()->GetIncognitoBrowserCount(),
            0u);
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, BuiltInBridgesRequest) {
  // No bridges.
  ASSERT_TRUE(
      SwitchToTorProfile(browser()->GetProfile(), GetTorLauncherFactory()));
  EXPECT_EQ(0u, test_url_loader_factory_.total_requests())
      << "No requests expected";

  tor::BridgesConfig bridges_config;
  bridges_config.use_bridges = tor::BridgesConfig::Usage::kBuiltIn;
  TorProfileServiceFactory::SetTorBridgesConfig(bridges_config);

  test_url_loader_factory_.WaitForRequest(
      GURL("https://bridges.torproject.org/moat/circumvention/builtin"));
  EXPECT_EQ(1u, test_url_loader_factory_.total_requests());
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest,
                       BuiltInBridgesRequestOnOpenWindow) {
  tor::BridgesConfig bridges_config;
  bridges_config.use_bridges = tor::BridgesConfig::Usage::kBuiltIn;
  TorProfileServiceFactory::SetTorBridgesConfig(bridges_config);

  ASSERT_TRUE(
      SwitchToTorProfile(browser()->GetProfile(), GetTorLauncherFactory()));

  test_url_loader_factory_.WaitForRequest(
      GURL("https://bridges.torproject.org/moat/circumvention/builtin"));
  EXPECT_EQ(1u, test_url_loader_factory_.total_requests());
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerTest, NoBuiltInBridgesRequest) {
  {
    // No bridges.
    ASSERT_TRUE(
        SwitchToTorProfile(browser()->GetProfile(), GetTorLauncherFactory()));
    EXPECT_EQ(0u, test_url_loader_factory_.total_requests());
  }
  {
    tor::BridgesConfig bridges_config;
    bridges_config.use_bridges = tor::BridgesConfig::Usage::kNotUsed;
    TorProfileServiceFactory::SetTorBridgesConfig(bridges_config);
    EXPECT_EQ(0u, test_url_loader_factory_.total_requests());
  }
  {
    tor::BridgesConfig bridges_config;
    bridges_config.use_bridges = tor::BridgesConfig::Usage::kRequest;
    TorProfileServiceFactory::SetTorBridgesConfig(bridges_config);
    EXPECT_EQ(0u, test_url_loader_factory_.total_requests());
  }
  {
    tor::BridgesConfig bridges_config;
    bridges_config.use_bridges = tor::BridgesConfig::Usage::kProvide;
    TorProfileServiceFactory::SetTorBridgesConfig(bridges_config);
    EXPECT_EQ(0u, test_url_loader_factory_.total_requests());
  }
}

// The system proxy resolver ignores the ProxyConfigService where Tor's proxy is
// set, so Tor profiles must not get one.
class TorProfileManagerSystemProxyResolverTest : public TorProfileManagerTest {
 protected:
  // Not set at startup, so real contexts never launch the resolver service.
  network::mojom::NetworkContextParamsPtr ConfigureNetworkContextParams(
      Profile* profile) {
    base::test::ScopedCommandLine scoped_command_line;
    scoped_command_line.GetProcessCommandLine()->AppendSwitch(
        switches::kUseSystemProxyResolver);
    auto params = network::mojom::NetworkContextParams::New();
    auto cert_verifier_params =
        cert_verifier::mojom::CertVerifierCreationParams::New();
    ProfileNetworkContextServiceFactory::GetForContext(profile)
        ->ConfigureNetworkContextParams(
            /*in_memory=*/true, base::FilePath(), params.get(),
            cert_verifier_params.get());
    return params;
  }
};

IN_PROC_BROWSER_TEST_F(TorProfileManagerSystemProxyResolverTest,
                       TorProfileHasNoSystemProxyResolver) {
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || \
    (BUILDFLAG(IS_LINUX) && BUILDFLAG(USE_DBUS))
  // Other profiles get it, which also shows that the switch took effect.
  EXPECT_TRUE(ConfigureNetworkContextParams(browser()->GetProfile())
                  ->system_proxy_resolver.is_valid());
#endif

  BrowserWindowInterface* tor_browser =
      SwitchToTorProfile(browser()->GetProfile(), GetTorLauncherFactory());
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();
  ASSERT_TRUE(tor_profile->IsTor());
  EXPECT_FALSE(ConfigureNetworkContextParams(tor_profile)
                   ->system_proxy_resolver.is_valid());
}

#if BUILDFLAG(ENABLE_EXTENSIONS)
class TorProfileManagerExtensionTest : public extensions::ExtensionBrowserTest {
 public:
  void SetUpOnMainThread() override {
    extensions::ExtensionBrowserTest::SetUpOnMainThread();

    // Override extension data dir.
    base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dir_);
    extension_path_ = test_data_dir_.AppendASCII("extensions")
                          .AppendASCII("trivial_extension");
    incognito_not_allowed_ext_path_ =
        test_data_dir_.AppendASCII("extensions")
            .AppendASCII("trivial_extension_incognito_not_allowed");
  }

  base::FilePath extension_path() const { return extension_path_; }
  base::FilePath incognito_not_allowed_ext_path() const {
    return incognito_not_allowed_ext_path_;
  }

  TorLauncherFactory* GetTorLauncherFactory() {
    return &MockTorLauncherFactory::GetInstance();
  }

 private:
  base::FilePath extension_path_;
  base::FilePath incognito_not_allowed_ext_path_;
};

IN_PROC_BROWSER_TEST_F(TorProfileManagerExtensionTest,
                       SwitchToTorProfileIncognitoEnabled) {
  Profile* parent_profile = ProfileManager::GetLastUsedProfile();
  ASSERT_TRUE(parent_profile);

  // Install an extension in parent profile and enable in incognito.
  const extensions::Extension* extension =
      InstallExtension(extension_path(), 1);
  const std::string id = extension->id();
  extensions::ExtensionPrefs* parent_extension_prefs =
      extensions::ExtensionPrefs::Get(parent_profile);
  parent_extension_prefs->SetIsIncognitoEnabled(id, true);

  BrowserWindowInterface* tor_browser =
      SwitchToTorProfile(parent_profile, GetTorLauncherFactory());
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();
  ASSERT_TRUE(tor_profile->IsTor());
  EXPECT_TRUE(tor_profile->IsOffTheRecord());
  EXPECT_EQ(tor_profile->GetOriginalProfile(), parent_profile);

  // The installed extension should be accessible in Tor.
  EXPECT_TRUE(extensions::util::IsIncognitoEnabled(id, tor_profile));
  EXPECT_TRUE(extensions::util::IsIncognitoEnabled(id, parent_profile));
  // Tor OTR and regular profile shares same registry
  extensions::ExtensionRegistry* parent_registry =
      extensions::ExtensionRegistry::Get(parent_profile);
  extensions::ExtensionRegistry* tor_registry =
      extensions::ExtensionRegistry::Get(tor_profile);
  EXPECT_EQ(parent_registry, tor_registry);
  EXPECT_TRUE(tor_registry->GetExtensionById(
      id, extensions::ExtensionRegistry::EVERYTHING));

  // Component extension should always be allowed
  extension_registrar()->RemoveExtension(
      extension->id(), extensions::UnloadedExtensionReason::UNINSTALL);
  const extensions::Extension* component_extension =
      LoadExtensionAsComponent(extension_path());
  ASSERT_TRUE(component_extension);
  parent_extension_prefs->SetIsIncognitoEnabled(component_extension->id(),
                                                false);
  EXPECT_TRUE(extensions::util::IsIncognitoEnabled(component_extension->id(),
                                                   tor_profile));
}

IN_PROC_BROWSER_TEST_F(TorProfileManagerExtensionTest, CookiesEvents) {
  testing::Mock::AllowLeak(GetTorLauncherFactory());
  auto* tor_cookies_api =
      extensions::CookiesAPI::GetFactoryInstance()->Get(profile());

  extensions::EventListenerInfo details("chrome.cookies.onChanged", "id",
                                        GURL("https://a.com"),
                                        /*filter=*/nullptr, profile());

  tor_cookies_api->OnListenerAdded(details);

  // Create Tor OTR-"main" profile.
  ASSERT_TRUE(SwitchToTorProfile(profile(), GetTorLauncherFactory()));

  // Call to CookiesEventRouter::OnCookieChange for Tor OTR profile shouldn't
  // crash.
  extensions::OnCookieChangeExposeForTesting::CallOnCookieChangeForOtr(
      tor_cookies_api);

  // Create the main OTR profile, should not crash.
  profile()->GetPrimaryOTRProfile(true);
}

#endif

// Copyright (c) 2027 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>

#include "base/command_line.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/ui/views/permissions/permission_lifetime_combobox_view.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/permissions/embedded_permission_prompt_ask_view.h"
#include "chrome/browser/ui/views/permissions/embedded_permission_prompt_base_view.h"
#include "chrome/browser/ui/views/permissions/embedded_permission_prompt_previously_denied_view.h"
#include "chrome/test/interaction/interactive_browser_test.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/permissions/permission_util.h"
#include "components/strings/grit/components_strings.h"
#include "content/public/test/browser_test.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/device/public/cpp/test/scoped_geolocation_overrider.h"
#include "services/device/public/mojom/geoposition.mojom.h"
#include "third_party/blink/public/common/features_generated.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/views_switches.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace {

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kWebContentsElementId);
DEFINE_LOCAL_CUSTOM_ELEMENT_EVENT_TYPE(kPermissionElementVisibleEvent);

}  // namespace

// Brave has no one-time permission grants, so an embedded permission prompt
// (PEPC) must never offer "Allow this time": accepting it would ask for a
// content setting that no provider stores. The prompt offers the permission
// lifetime combobox of the non-embedded prompt bubble instead.
class BraveEmbeddedPermissionPromptInteractiveTest
    : public InteractiveBrowserTest {
 public:
  BraveEmbeddedPermissionPromptInteractiveTest() {
    feature_list_.InitWithFeatures(
        {blink::features::kGeolocationElement,
         blink::features::kBypassPepcSecurityForTesting},
        {});
  }

  ~BraveEmbeddedPermissionPromptInteractiveTest() override = default;

  // InteractiveBrowserTest:
  void SetUp() override {
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    https_server_.ServeFilesFromSourceDirectory(GetChromeTestDataDir());
    ASSERT_TRUE(https_server_.InitializeAndListen());
    InteractiveBrowserTest::SetUp();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InteractiveBrowserTest::SetUpCommandLine(command_line);
    // Prompt buttons otherwise disregard clicks that arrive right after the
    // prompt is shown.
    command_line->AppendSwitch(
        views::switches::kDisableInputEventActivationProtectionForTesting);
  }

  void SetUpOnMainThread() override {
    InteractiveBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    https_server_.StartAcceptingConnections();
    geolocation_overrider_ =
        std::make_unique<device::ScopedGeolocationOverrider>(
            /*latitude=*/37.7749, /*longitude=*/-122.4194);

    // The prompt is anchored to the clicked element, so the window has to be
    // large enough to fit it.
    BrowserView::GetBrowserViewForBrowser(browser())->GetWidget()->SetBounds(
        {10, 10, 800, 800});
  }

  void TearDownOnMainThread() override {
    EXPECT_TRUE(https_server_.ShutdownAndWaitUntilComplete());
    InteractiveBrowserTest::TearDownOnMainThread();
  }

 protected:
  GURL GetURL() {
    return https_server_.GetURL("a.test",
                                "/permissions/permission_element.html");
  }

  ContentSettingsType GeolocationType() const {
    return permissions::PermissionUtil::GetGeolocationType();
  }

  HostContentSettingsMap* content_settings() {
    return HostContentSettingsMapFactory::GetForProfile(
        browser()->GetProfile());
  }

  ContentSetting GetGeolocationSetting() {
    return content_settings()->GetContentSetting(GetURL(), GetURL(),
                                                 GeolocationType());
  }

  // Clicks the <geolocation> permission element of the test page, which shows
  // the embedded permission prompt.
  auto ShowPromptForGeolocation() {
    StateChange element_visible;
    element_visible.where = DeepQuery{"#geolocation"};
    element_visible.type = StateChange::Type::kExists;
    element_visible.event = kPermissionElementVisibleEvent;
    return Steps(
        InstrumentTab(kWebContentsElementId),
        NavigateWebContents(kWebContentsElementId, GetURL()),
        WaitForStateChange(kWebContentsElementId, element_visible),
        ExecuteJsAt(kWebContentsElementId, element_visible.where, "click"),
        InAnyContext(
            WaitForShow(EmbeddedPermissionPromptBaseView::kMainViewId)));
  }

  auto CheckButtonLabel(ui::ElementIdentifier button, int label_string_id) {
    return InAnyContext(
        CheckViewProperty(button, &views::LabelButton::GetText,
                          l10n_util::GetStringUTF16(label_string_id)));
  }

  auto SetGeolocationSetting(ContentSetting setting) {
    return Do([this, setting]() {
      content_settings()->SetContentSettingDefaultScope(
          GetURL(), GetURL(), GeolocationType(), setting);
    });
  }

  base::test::ScopedFeatureList feature_list_;

 private:
  net::EmbeddedTestServer https_server_{net::EmbeddedTestServer::TYPE_HTTPS};
  std::unique_ptr<device::ScopedGeolocationOverrider> geolocation_overrider_;
};

// The Ask view offers both "Allow while visiting this site" and "Allow this
// time" upstream. Only the durable one remains, together with the lifetime
// combobox that states for how long it is granted.
IN_PROC_BROWSER_TEST_F(BraveEmbeddedPermissionPromptInteractiveTest,
                       AskViewOffersLifetimeOptions) {
  RunTestSequence(
      ShowPromptForGeolocation(),
      InAnyContext(
          EnsureNotPresent(EmbeddedPermissionPromptAskView::kAllowThisTimeId)),
      InAnyContext(WaitForShow(PermissionLifetimeComboboxView::kComboboxId)),
      CheckButtonLabel(EmbeddedPermissionPromptAskView::kAllowId,
                       IDS_PERMISSION_ALLOW),
      InAnyContext(PressButton(EmbeddedPermissionPromptAskView::kAllowId),
                   WaitForHide(EmbeddedPermissionPromptBaseView::kMainViewId)),
      CheckResult([this]() { return GetGeolocationSetting(); },
                  CONTENT_SETTING_ALLOW));
}

// The previously denied view offers "Allow this time" as its only grant button
// upstream, so that button becomes a durable "Allow" instead of disappearing.
IN_PROC_BROWSER_TEST_F(BraveEmbeddedPermissionPromptInteractiveTest,
                       PreviouslyDeniedViewOffersLifetimeOptions) {
  RunTestSequence(
      SetGeolocationSetting(CONTENT_SETTING_BLOCK), ShowPromptForGeolocation(),
      InAnyContext(EnsureNotPresent(
          EmbeddedPermissionPromptPreviouslyDeniedView::kAllowThisTimeId)),
      InAnyContext(WaitForShow(PermissionLifetimeComboboxView::kComboboxId)),
      CheckButtonLabel(EmbeddedPermissionPromptBaseView::kBraveAllowId,
                       IDS_PERMISSION_ALLOW),
      InAnyContext(PressButton(EmbeddedPermissionPromptBaseView::kBraveAllowId),
                   WaitForHide(EmbeddedPermissionPromptBaseView::kMainViewId)),
      CheckResult([this]() { return GetGeolocationSetting(); },
                  CONTENT_SETTING_ALLOW));
}

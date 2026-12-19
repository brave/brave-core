/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <string>
#include <utility>

#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_browser_features.h"
#include "chrome/browser/extensions/api/side_panel/side_panel_service.h"
#include "chrome/browser/extensions/extension_browsertest.h"
#include "chrome/browser/extensions/extension_tab_util.h"
#include "chrome/browser/extensions/extension_view.h"
#include "chrome/browser/extensions/extension_view_host.h"
#include "chrome/browser/flags/android/chrome_feature_list.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/extensions/extension_action_delegate.h"
#include "chrome/browser/ui/extensions/extension_action_view_model.h"
#include "chrome/browser/ui/extensions/extension_popup_types.h"
#include "chrome/browser/ui/extensions/extension_side_panel_utils.h"
#include "chrome/browser/ui/extensions/extensions_container.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/common/extensions/api/side_panel.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "extensions/browser/extension_host.h"
#include "extensions/browser/extension_host_registry.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/view_type.mojom.h"
#include "extensions/test/extension_test_message_listener.h"
#include "extensions/test/test_extension_dir.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "ui/gfx/native_ui_types.h"

namespace extensions {

namespace {

constexpr char kManifest[] = R"({
  "name": "Side panel",
  "version": "1.0",
  "manifest_version": 3,
  "action": {},
  "side_panel": {"default_path": "panel.html"},
  "permissions": ["sidePanel"],
  "background": {"service_worker": "background.js"}
})";

constexpr char kBackgroundJs[] = R"(
  chrome.sidePanel.onOpened.addListener(
      info => chrome.test.sendMessage('opened ' + info.path));
  chrome.sidePanel.onClosed.addListener(
      info => chrome.test.sendMessage('closed ' + info.path));
  chrome.test.sendMessage('ready');
)";

constexpr char kOpened[] = "opened /panel.html";
constexpr char kClosed[] = "closed /panel.html";
constexpr char kTabOpened[] = "opened /tab.html";
constexpr char kTabClosed[] = "closed /tab.html";

// Owns the popup's host and acts as its view, like the popup sheet does.
class FakePopupDelegate final : public ExtensionActionDelegate,
                                public ExtensionView {
 public:
  void AttachToModel(ExtensionActionViewModel* model) override {}
  void DetachFromModel() override {}
  void RegisterCommand() override {}
  void UnregisterCommand() override {}
  bool IsShowingPopup() const override { return !!host_; }
  void HidePopup() override { host_.reset(); }
  gfx::NativeView GetPopupNativeViewForTesting() override {
    return gfx::NativeView();
  }
  void TriggerPopup(std::unique_ptr<ExtensionViewHost> host,
                    PopupShowAction show_action,
                    bool by_user,
                    ShowPopupCallback callback) override {
    host_ = std::move(host);
    host_->set_view(this);
    host_->CreateRendererSoon();
  }
  void ShowContextMenuAsFallback() override {}
  void CloseExtensionsMenuIfOpen() override {}

  // ExtensionView:
  void ResizeDueToAutoResize(content::WebContents* web_contents,
                             const gfx::Size& new_size) override {}
  void RenderFrameCreated(
      content::RenderFrameHost* render_frame_host) override {}
  bool HandleKeyboardEvent(
      content::WebContents* source,
      const input::NativeWebKeyboardEvent& event) override {
    return false;
  }
  void OnLoaded() override {}

 private:
  std::unique_ptr<ExtensionViewHost> host_;
};

// The real container is backed by the Java toolbar, which browser tests lack.
class FakeExtensionsContainer final : public ExtensionsContainer {
 public:
  FakeExtensionsContainer(BrowserWindowInterface& browser_window,
                          const ExtensionId& extension_id)
      : action_(ExtensionActionViewModel::Create(
            extension_id,
            &browser_window,
            std::make_unique<FakePopupDelegate>())),
        scoped_data_(browser_window.GetUnownedUserDataHost(), *this) {}

  ExtensionActionViewModel* action() { return action_.get(); }

  // ExtensionsContainer:
  ToolbarActionViewModel* GetActionForId(
      const std::string& action_id) override {
    return action_id == action_->GetId() ? action_.get() : nullptr;
  }
  void HideActivePopup() override { action_->HidePopup(); }
  void CloseExtensionsMenuIfOpen() override {}
  bool ShowToolbarActionPopupForAPICall(const std::string& action_id,
                                        ShowPopupCallback callback) override {
    return false;
  }
  void ToggleExtensionsMenu() override {}
  bool HasAnyExtensions() const override { return true; }

 private:
  std::unique_ptr<ExtensionActionViewModel> action_;
  ui::ScopedUnownedUserData<ExtensionsContainer> scoped_data_;
};

}  // namespace

// Phones have no side panel UI, so side panels show in the popup sheet.
class ExtensionSidePanelPopupBrowserTest : public ExtensionBrowserTest {
 public:
  ExtensionSidePanelPopupBrowserTest() {
    feature_list_.InitWithFeatures({features::kBraveAndroidExtensions},
                                   {chrome::android::kEnableAndroidSidePanel});
  }

  void SetUpOnMainThread() override {
    ExtensionBrowserTest::SetUpOnMainThread();
    ASSERT_FALSE(SidePanelUI::From(browser_window_interface()));

    test_dir_.WriteManifest(kManifest);
    test_dir_.WriteFile(FILE_PATH_LITERAL("background.js"), kBackgroundJs);
    test_dir_.WriteFile(FILE_PATH_LITERAL("panel.html"),
                        "<html><body>Panel</body></html>");
    test_dir_.WriteFile(FILE_PATH_LITERAL("tab.html"),
                        "<html><body>Tab panel</body></html>");
    ExtensionTestMessageListener ready_listener("ready");
    extension_ = LoadExtension(test_dir_.UnpackedPath());
    ASSERT_TRUE(extension_);
    ASSERT_TRUE(ready_listener.WaitUntilSatisfied());
    ASSERT_FALSE(ExtensionsContainer::From(*browser_window_interface()));
    container_ = std::make_unique<FakeExtensionsContainer>(
        *browser_window_interface(), extension_->id());
  }

  void TearDownOnMainThread() override {
    container_.reset();
    ExtensionBrowserTest::TearDownOnMainThread();
  }

 protected:
  ExtensionActionViewModel* GetAction() { return container_->action(); }

  ExtensionHost* GetSidePanelHost() {
    for (ExtensionHost* host :
         ExtensionHostRegistry::Get(profile())->GetHostsForExtension(
             extension_->id())) {
      if (host->extension_host_type() == mojom::ViewType::kExtensionSidePanel) {
        return host;
      }
    }
    return nullptr;
  }

  // Toggles the side panel as with openPanelOnActionClick and waits for
  // sidePanel.onOpened.
  void OpenSidePanel(base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    ExtensionTestMessageListener opened_listener(kOpened);
    side_panel_util::ToggleExtensionSidePanel(browser_window_interface(),
                                              extension_->id());
    ASSERT_TRUE(opened_listener.WaitUntilSatisfied());
    ASSERT_TRUE(GetSidePanelHost());
    EXPECT_TRUE(GetAction()->IsShowingPopup());
  }

  // Waits for sidePanel.onClosed and for the popup to go away.
  void WaitForClosed(ExtensionTestMessageListener& closed_listener,
                     base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    ASSERT_TRUE(closed_listener.WaitUntilSatisfied());
    ASSERT_TRUE(base::test::RunUntil([&] { return !GetSidePanelHost(); }));
    EXPECT_FALSE(GetAction()->IsShowingPopup());
  }

  // Calls `api_call` (a promise-returning sidePanel call) and returns "ok" or
  // the error. The user gesture only covers the synchronous call.
  std::string CallSidePanelApi(const std::string& api_call) {
    const base::Value result = ExecuteScriptInBackgroundPage(
        extension_->id(),
        base::StrCat({"chrome.test.runWithUserGesture(() => ", api_call,
                      ".then(() => chrome.test.sendScriptResult('ok'),"
                      " e => chrome.test.sendScriptResult(e.message)));"}));
    return result.is_string() ? result.GetString() : "no result";
  }

  void SetTabOptions(bool enabled) {
    api::side_panel::PanelOptions options;
    options.tab_id = GetActiveTabId();
    options.path = "tab.html";
    options.enabled = enabled;
    SidePanelService::Get(profile())->SetOptions(*extension_,
                                                 std::move(options));
  }

  int GetActiveTabId() {
    return ExtensionTabUtil::GetTabId(GetActiveWebContents());
  }

  int GetWindowId() {
    return ExtensionTabUtil::GetWindowId(browser_window_interface());
  }

  scoped_refptr<const Extension> extension_;

 private:
  std::unique_ptr<FakeExtensionsContainer> container_;
  base::test::ScopedFeatureList feature_list_;
  TestExtensionDir test_dir_;
};

IN_PROC_BROWSER_TEST_F(ExtensionSidePanelPopupBrowserTest,
                       ToggleShowsSidePanelInPopup) {
  ASSERT_NO_FATAL_FAILURE(OpenSidePanel());
}

IN_PROC_BROWSER_TEST_F(ExtensionSidePanelPopupBrowserTest,
                       HidingPopupDispatchesOnClosed) {
  ASSERT_NO_FATAL_FAILURE(OpenSidePanel());

  ExtensionTestMessageListener closed_listener(kClosed);
  GetAction()->HidePopup();
  WaitForClosed(closed_listener);
}

IN_PROC_BROWSER_TEST_F(ExtensionSidePanelPopupBrowserTest,
                       SidePanelOpenShowsPopup) {
  ExtensionTestMessageListener opened_listener(kOpened);
  ASSERT_EQ("ok", CallSidePanelApi(absl::StrFormat(
                      "chrome.sidePanel.open({tabId: %d})", GetActiveTabId())));
  ASSERT_TRUE(opened_listener.WaitUntilSatisfied());
  EXPECT_TRUE(GetSidePanelHost());
  EXPECT_TRUE(GetAction()->IsShowingPopup());
}

IN_PROC_BROWSER_TEST_F(ExtensionSidePanelPopupBrowserTest,
                       SidePanelCloseClosesPopup) {
  ASSERT_NO_FATAL_FAILURE(OpenSidePanel());

  ExtensionTestMessageListener closed_listener(kClosed);
  ASSERT_EQ("ok",
            CallSidePanelApi(absl::StrFormat(
                "chrome.sidePanel.close({windowId: %d})", GetWindowId())));
  WaitForClosed(closed_listener);
}

IN_PROC_BROWSER_TEST_F(ExtensionSidePanelPopupBrowserTest,
                       TabSpecificSidePanelShowsInPopup) {
  SetTabOptions(/*enabled=*/true);

  ExtensionTestMessageListener opened_listener(kTabOpened);
  ASSERT_EQ("ok", CallSidePanelApi(absl::StrFormat(
                      "chrome.sidePanel.open({tabId: %d})", GetActiveTabId())));
  ASSERT_TRUE(opened_listener.WaitUntilSatisfied());
  EXPECT_TRUE(GetAction()->IsShowingPopup());
}

// Disabling the global panel must not close a tab-specific one, only
// disabling it for that tab does.
IN_PROC_BROWSER_TEST_F(ExtensionSidePanelPopupBrowserTest,
                       DisablingTabSpecificSidePanelClosesPopup) {
  SetTabOptions(/*enabled=*/true);
  ExtensionTestMessageListener opened_listener(kTabOpened);
  ASSERT_EQ("ok", CallSidePanelApi(absl::StrFormat(
                      "chrome.sidePanel.open({tabId: %d})", GetActiveTabId())));
  ASSERT_TRUE(opened_listener.WaitUntilSatisfied());

  api::side_panel::PanelOptions global_options;
  global_options.enabled = false;
  SidePanelService::Get(profile())->SetOptions(*extension_,
                                               std::move(global_options));
  EXPECT_TRUE(GetAction()->IsShowingPopup());

  ExtensionTestMessageListener closed_listener(kTabClosed);
  SetTabOptions(/*enabled=*/false);
  WaitForClosed(closed_listener);
}

IN_PROC_BROWSER_TEST_F(ExtensionSidePanelPopupBrowserTest,
                       DisablingSidePanelClosesPopup) {
  ASSERT_NO_FATAL_FAILURE(OpenSidePanel());

  ExtensionTestMessageListener closed_listener(kClosed);
  api::side_panel::PanelOptions options;
  options.enabled = false;
  SidePanelService::Get(profile())->SetOptions(*extension_, std::move(options));
  WaitForClosed(closed_listener);
}

IN_PROC_BROWSER_TEST_F(ExtensionSidePanelPopupBrowserTest,
                       DisabledSidePanelDoesNotShow) {
  api::side_panel::PanelOptions options;
  options.enabled = false;
  SidePanelService::Get(profile())->SetOptions(*extension_, std::move(options));

  side_panel_util::ToggleExtensionSidePanel(browser_window_interface(),
                                            extension_->id());
  EXPECT_FALSE(GetSidePanelHost());
  EXPECT_FALSE(GetAction()->IsShowingPopup());
}

// Opening for a tab other than the active one must not show over the active
// tab.
IN_PROC_BROWSER_TEST_F(ExtensionSidePanelPopupBrowserTest,
                       OpenForInactiveTabIsIgnored) {
  std::unique_ptr<content::WebContents> other_contents =
      content::WebContents::Create(
          content::WebContents::CreateParams(profile()));
  side_panel_util::OpenContextualExtensionSidePanel(
      *browser_window_interface(), *other_contents, extension_->id());
  EXPECT_FALSE(GetSidePanelHost());
  EXPECT_FALSE(GetAction()->IsShowingPopup());
}

}  // namespace extensions

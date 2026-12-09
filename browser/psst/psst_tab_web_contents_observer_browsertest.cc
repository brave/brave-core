// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/psst/psst_tab_web_contents_observer.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/files/file_util.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/string_util.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/psst/psst_settings_service_factory.h"
#include "brave/browser/ui/views/infobars/brave_confirm_infobar.h"
#include "brave/browser/ui/webui/psst/brave_psst_dialog_ui.h"
#include "brave/components/psst/buildflags/buildflags.h"
#include "brave/components/psst/core/browser/pref_names.h"
#include "brave/components/psst/core/browser/psst_rule.h"
#include "brave/components/psst/core/browser/psst_rule_registry.h"
#include "brave/components/psst/core/browser/psst_settings_service.h"
#include "brave/components/psst/core/common/features.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_actions.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/location_bar/icon_label_bubble_view.h"
#include "chrome/browser/ui/views/page_action/page_action_view.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/infobars/core/confirm_infobar_delegate.h"
#include "components/infobars/core/infobar.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/actions/actions.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/menu/menu_controller.h"
#include "ui/views/controls/menu/menu_item_view.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_utils.h"
#include "url/gurl.h"

namespace psst {

namespace {
constexpr char kExpectedSchema[] = "chrome";
constexpr char kExpectedHost[] = "psst";

constexpr char kASiteSignedInUserId[] = "a_test_user";
constexpr char kBSiteSignedInUserId[] = "b_test_user";

constexpr char16_t kUserScriptLogPrefix[] = u"[PSST USER SCRIPT] Current URL: ";
constexpr char16_t kPolicyScriptLogPrefix[] =
    u"[PSST POLICY SCRIPT] Current URL: ";

// Two independent rules (sites "a" and "b") so tests can exercise PSST flows
// running in separate tabs at the same time.
constexpr char kPsstJson[] = R"([
    {
        "name": "a",
        "include": [
            "https://a.test/*"
        ],
        "exclude": [
        ],
        "version": 1,
        "user_script": "user.js",
        "policy_script": "policy.js"
    },
    {
        "name": "b",
        "include": [
            "https://b.test/*"
        ],
        "exclude": [
        ],
        "version": 1,
        "user_script": "user.js",
        "policy_script": "policy.js"
    }
])";

constexpr char kPsstCrxManifest[] = R"(
{
  "description": "Brave Privacy Settings Selection for
  Sites Tool (PSSST) Files",
  "key": "MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAphUFFHyK+qUOXSw3OJXRQwKs
  79bt7zqnmkeFp/szXmmhj6/i4fmNiXVaxFuVOryM9OiaVxBIGHjN1BWYCQdylgbmgVTqLWpJAy/A
  AKEH9/Q68yWfQnN5sg1miNir+0I1SpCiT/Dx2N7s28WNnzD2e6/7Umx+zRXkRtoPX0xAecgUeyOZ
  crpZXJ4CG8dTJInhv7Fly/U8V/KZhm6ydKlibwsh2CB588/FlvQUzi5ZykXnPfzlsNLyyQ8fy6/+
  8hzSE5x4HTW5fy3TIRvmDi/7HmW+evvuMIPl1gtVe4HKOZ7G8UaznjXBfspszHU1fqTiZWeCPb53
  uemo1a+rdnSHXwIDAQAB",
  "manifest_version": 2,
  "name": "Brave Privacy Settings Selection for Sites Tool (PSSST) Files",
  "version": "1.0.0"
})";

// Placeholders: $1 = server port, $2 = host (e.g. "a.test"), $3 = test data
// file prefix (e.g. "a_test"), so the same template can be instantiated for
// multiple independent PSST-supported sites.
constexpr char kPsstCrxUserScriptTemplate[] = R"(
(() => {
  const getUserId = () => {
    return document.getElementById("current_user_id")?.textContent
  }
  const curUrl = window.location.href
  console.log("[PSST USER SCRIPT] Current URL: " + curUrl);

  // Mirrors real per-site scripts (e.g. linkedin/user.js): initial_execution
  // is true whenever the flow has no saved state yet - the very first
  // execution, and again after the completing task removes the psst key and
  // returns next_url = start_url. It is false while a flow is in progress and
  // state is present. So when the tab navigates back to start_url, the user
  // script sees getItem('psst') === null → initial_execution = true.
  const initial_execution = sessionStorage.getItem('psst') === null;

  return {
    user_id: getUserId(),
    initial_execution,
    share_experience_link: "https://$2:$1/",
    site_name: '$2',
    tasks: [
      {
        uid: '1',
        url: 'https://$2:$1/$3_1.html',
        description: '$3_1.html',
        selector: '#test1Checkbox',
        turn_off: false,
      },
      {
        uid: '2',
        url: 'https://$2:$1/$3_2.html',
        description: '$3_2.html',
        selector: '#test2Checkbox',
        turn_off: false,
      }
    ]
  }
})();)";

constexpr char kPsstCrxPolicyScriptTemplate[] = R"(
const curUrl = window.location.href;
console.log("[PSST POLICY SCRIPT] Current URL: " + curUrl);

// Timeout to wait for the URL opening
const WAIT_FOR_PAGE_TIMEOUT = 1000;
const WAIT_FOR_PAGE_ATTEMPTS_COUNT = 6;

// Use tasks as list of the policy settings tasks to apply
const PSST_TASKS = window.__bravePsstParams.tasks;
const PSST_TASKS_LENGTH = window.__bravePsstParams.tasks?.length ?? 0;

// Flag which is present only for the first (initial) execution
const PSST_INITIAL_EXECUTION_FLAG =
  window.__bravePsstParams.initial_execution ?? false;

const PSST_CHECK_SETTINGS_LOADED =
  window.__bravePsstParams.psst_settings_status ?? null;

const PSST_STORAGE_KEY = 'psst';

// State of operations
const psstState = {
  STARTED: "started",
  COMPLETED: "completed"
};

const checkCheckboxes = (resolve, reject, selector, turnOff) => {
  const checkbox = document.querySelector(selector);

  if (checkbox && checkbox.type === 'checkbox') {
    if (turnOff) {
      if (checkbox.checked) {
        checkbox.click();
      }
    } else {
      if (!checkbox.checked) {
        checkbox.click();
      }
    }
    resolve(true);
  } else {
    reject('No checkbox found');
  }
};

const waitForCheckboxToLoadWithTimeout = (selector, turnOff) => {
  return new Promise((resolve, reject) => {
    let intervalId = null;
    let attemptCount = 0;

    const wrappedResolve = (value) => {
      if (intervalId) clearInterval(intervalId);
      resolve(value);
    };

    const wrappedReject = (error) => {
      attemptCount++;
      if (attemptCount >= WAIT_FOR_PAGE_ATTEMPTS_COUNT) {
        if (intervalId) clearInterval(intervalId);
        reject(
          `Checkbox not found after ${WAIT_FOR_PAGE_ATTEMPTS_COUNT} attempts`
        );
      }
    };

    intervalId = setInterval(() => {
      checkCheckboxes(wrappedResolve, wrappedReject, selector, turnOff);
    }, WAIT_FOR_PAGE_TIMEOUT);
  });
};

const getAvailableTasks = (psst) => {
  return (psst?.tasks_list?.length ?? 0) + (psst?.current_task ? 1 : 0);
};

const getProcessedTasks = (psst) => {
  return (psst?.applied_tasks?.length ?? 0) + (psst?.errors?.length ?? 0);
};

const calculateProgress = (psstObj) => {
  const processed = Number(getProcessedTasks(psstObj)) || 0;
  const available = Number(getAvailableTasks(psstObj)) || 0;
  const total = processed + available;

  return total === 0 ? 0 : Math.round((processed / total) * 100);
};

const cleanPsstDataStorage = () => {
  try {
    sessionStorage.removeItem(PSST_STORAGE_KEY);
  } catch (error) {}
}

const getResult = (psst, nextUrl) => {
  const result_value = {
    psst: psst,
    next_url: nextUrl
  };
  console.log("[PSST POLICY SCRIPT] Result:", JSON.stringify(result_value));
  return result_value;
};

const createInitData = () => {
  const taskArray = Array.isArray(PSST_TASKS) ? PSST_TASKS : [];
  const first_task = taskArray[0] || null;

  const psst = {
    state: psstState.STARTED,
    tasks_list: taskArray.slice(1),
    start_url: globalThis.location.href,
    progress: 0,
    current_task: first_task,
    applied_tasks: []
  };
  return [psst, first_task?.url ?? null];
};

const savePsstData = (psst) => {
  // Save the psst object to session storage.
  globalThis.parent.sessionStorage.setItem(
    PSST_STORAGE_KEY,
    JSON.stringify(psst)
  );
};

const moveCurrentTask = (psstObj, errorMessage) => {
  if (!psstObj.current_task) {
    return;
  }

  const completedTask = errorMessage ? {
    uid: psstObj.current_task.uid,
    url: psstObj.current_task.url,
    description: psstObj.current_task.description,
    error_description: errorMessage
  } : {
    uid: psstObj.current_task.uid,
    url: psstObj.current_task.url,
    description: psstObj.current_task.description
  };

  psstObj.applied_tasks.push(completedTask);
};

(async () => {
  const psstObj = JSON.parse(
    globalThis.parent.sessionStorage.getItem(PSST_STORAGE_KEY)
  );
  if (!psstObj || PSST_INITIAL_EXECUTION_FLAG) {
    const [psstObj, nextUrl] = createInitData()
    savePsstData(psstObj)
    return getResult(psstObj, nextUrl)
  }

  try {
    const current_task = psstObj.current_task
    await waitForCheckboxToLoadWithTimeout(
      current_task?.selector, current_task?.turn_off)
    moveCurrentTask(psstObj, null)
  } catch (error) {
    moveCurrentTask(psstObj, error)
  }

  const next_task = psstObj.tasks_list[0] || null;
  const hasMoreTasks = next_task !== null;

  Object.assign(psstObj, {
    tasks_list: hasMoreTasks ? psstObj.tasks_list.slice(1) : [],
    current_task: next_task,
    state: hasMoreTasks ? psstObj.state : psstState.COMPLETED
  });

  const nextUrl = hasMoreTasks ? next_task.url : psstObj.start_url;
  psstObj.progress = calculateProgress(psstObj)

  if (psstObj.state === psstState.COMPLETED) {
    // Clean up storage on finish
    cleanPsstDataStorage();
  } else {
    savePsstData(psstObj)
  }

  return getResult(psstObj, nextUrl)
})();
)";

// Tracks whether the infobar with `identifier` is currently present in the
// observed manager. The PSST flow shows and hides its infobar more than once
// per test (e.g. the infobar is shown again when the flow returns to the page
// it started on), so waiting is state-based: each Wait*() call returns as soon
// as the infobar is in the requested state.
class InfobarObserver : public infobars::InfoBarManager::Observer {
 public:
  InfobarObserver(infobars::InfoBarManager* manager,
                  infobars::InfoBarDelegate::InfoBarIdentifier identifier)
      : identifier_(identifier) {
    if (manager) {
      infobar_observation_.Observe(manager);
      // Check if the target infobar already exists
      infobar_present_ = HasTargetInfobar(*manager);
    }
  }
  ~InfobarObserver() override = default;

  bool WaitForInfobarAdded() { return WaitForInfobarPresent(true); }

  bool WaitForInfobarRemoved() { return WaitForInfobarPresent(false); }

  void OnInfoBarAdded(infobars::InfoBar* infobar) override {
    if (IsTargetInfobar(infobar)) {
      infobar_present_ = true;
    }
  }

  void OnInfoBarRemoved(infobars::InfoBar* infobar, bool animate) override {
    if (IsTargetInfobar(infobar)) {
      infobar_present_ = false;
    }
  }

  void OnManagerWillBeDestroyed(infobars::InfoBarManager* manager) override {
    // Quit any pending waits since the manager is being destroyed
    infobar_observation_.Reset();
  }

 private:
  bool IsTargetInfobar(infobars::InfoBar* infobar) const {
    return infobar && infobar->delegate() &&
           infobar->delegate()->GetIdentifier() == identifier_;
  }

  bool HasTargetInfobar(infobars::InfoBarManager& manager) const {
    return std::ranges::any_of(manager.infobars(),
                               [this](infobars::InfoBar* infobar) {
                                 return IsTargetInfobar(infobar);
                               });
  }

  // Returns false if the manager is destroyed or the wait times out.
  bool WaitForInfobarPresent(bool present) {
    if (!infobar_observation_.IsObserving()) {
      return false;  // Manager is destroyed
    }

    return base::test::RunUntil([&]() {
             return infobar_present_ == present ||
                    !infobar_observation_.IsObserving();
           }) &&
           infobar_present_ == present;
  }

  bool infobar_present_ = false;
  const infobars::InfoBarDelegate::InfoBarIdentifier identifier_;
  base::ScopedObservation<infobars::InfoBarManager,
                          infobars::InfoBarManager::Observer>
      infobar_observation_{this};
};

infobars::InfoBar* GetPsstInfobar(infobars::ContentInfoBarManager* manager) {
  auto infobar =
      std::ranges::find_if(manager->infobars(), [](infobars::InfoBar* infobar) {
        return infobar->GetIdentifier() ==
               infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE;
      });
  if (infobar == manager->infobars().end()) {
    return nullptr;
  }
  return *infobar;
}

void EraseIfPresent(std::vector<std::u16string>& items,
                    const std::u16string& target) {
  auto it = std::find(items.begin(), items.end(), target);
  if (it != items.end()) {
    items.erase(it);
  }
}

class PsstWebContentsConsoleObserver
    : public content::WebContentsConsoleObserver {
 public:
  PsstWebContentsConsoleObserver(
      content::WebContents* web_contents,
      const std::vector<std::u16string>& user_script_messages,
      const std::vector<std::u16string>& policy_script_messages)
      : content::WebContentsConsoleObserver(web_contents),
        user_script_messages_(user_script_messages),
        policy_script_messages_(policy_script_messages) {
    SetFilter(base::BindLambdaForTesting(
        [this](const content::WebContentsConsoleObserver::Message& message) {
          EraseIfPresent(user_script_messages_, message.message);
          EraseIfPresent(policy_script_messages_, message.message);
          return user_script_messages_.empty() &&
                 policy_script_messages_.empty();
        }));
  }

  bool CheckMessages() const {
    return user_script_messages_.empty() && policy_script_messages_.empty();
  }

 private:
  std::vector<std::u16string> user_script_messages_;
  std::vector<std::u16string> policy_script_messages_;
};

class DialogCloseObserver : public content::WebContentsObserver {
 public:
  explicit DialogCloseObserver(content::WebContents* web_contents)
      : content::WebContentsObserver(web_contents) {}

  void OnVisibilityChanged(content::Visibility visibility) override {
    if (visibility == content::Visibility::HIDDEN) {
      run_loop_.Quit();
    }
  }

  void Wait() { run_loop_.Run(); }

 private:
  base::RunLoop run_loop_;
};

std::string CreateTestURL(net::EmbeddedTestServer& https_server,
                          const std::string_view host,
                          const std::string_view path) {
  return https_server.GetURL(host, path).spec();
}

std::string CreateTestURL(net::EmbeddedTestServer& https_server,
                          const std::string_view path) {
  return CreateTestURL(https_server, "a.test", path);
}

// Returns the consent dialog's rendered `document.body` background color, as
// applied by the `--leo-color-container-background` CSS variable.
SkColor GetDialogBodyBackgroundColor(content::WebContents* dialog_wc) {
  const content::EvalJsResult result =
      content::EvalJs(dialog_wc,
                      "getComputedStyle(document.body).backgroundColor"
                      ".match(/\\d+(\\.\\d+)?/g).slice(0, 3).map(Number)");
  const base::ListValue& channels = result.ExtractList();
  return SkColorSetRGB(channels[0].GetInt(), channels[1].GetInt(),
                       channels[2].GetInt());
}

std::u16string CreateTestUtf16URL(net::EmbeddedTestServer& https_server,
                                  const std::string_view host,
                                  const std::string_view path) {
  return base::UTF8ToUTF16(CreateTestURL(https_server, host, path));
}

std::u16string CreateTestUtf16URL(net::EmbeddedTestServer& https_server,
                                  const std::string_view path) {
  return base::UTF8ToUTF16(CreateTestURL(https_server, path));
}

// Returns the root `MenuItemView` of the currently open context menu, or
// nullptr if no menu is open.
views::MenuItemView* GetActiveContextMenuRoot() {
  views::MenuController* const controller =
      views::MenuController::GetActiveInstance();
  if (!controller) {
    return nullptr;
  }
  views::MenuItemView* item = controller->GetSelectedMenuItem();
  while (item && item->GetParentMenuItem()) {
    item = item->GetParentMenuItem();
  }
  return item;
}

// Selects `item` in the active context menu and activates it via the Enter key,
// which routes through the real menu machinery to the menu model's
// ExecuteCommand().
void AcceptContextMenuItem(views::MenuItemView* item) {
  views::MenuController* const controller =
      views::MenuController::GetActiveInstance();
  ASSERT_TRUE(controller);
  controller->SelectItemAndOpenSubmenu(item);
  ui::KeyEvent return_event(ui::EventType::kKeyPressed, ui::VKEY_RETURN,
                            ui::EF_NONE);
  controller->OnWillDispatchKeyEvent(&return_event);
}

}  // namespace

class PsstTabWebContentsObserverBrowserTest : public PlatformBrowserTest {
 public:
  PsstTabWebContentsObserverBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {
    feature_list_.InitAndEnableFeature(psst::features::kEnablePsst);
  }
  ~PsstTabWebContentsObserverBrowserTest() override = default;

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();
    base::FilePath test_data_dir =
        base::PathService::CheckedGet(base::DIR_SRC_TEST_DATA_ROOT);

    https_server_.ServeFilesFromDirectory(
        test_data_dir.AppendASCII("brave/test/data/psst"));
    https_server_.AddDefaultHandlers(GetChromeTestDataDir());
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);

    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(https_server_.Start());

    profile_ = chrome_test_utils::GetProfile(this);
    psst_settings_service_ =
        PsstSettingsServiceFactory::GetForProfile(profile_);

    ASSERT_TRUE(install_dir_.CreateUniqueTempDir());
    const base::FilePath crx_path = install_dir_.GetPath();

    ASSERT_TRUE(base::WriteFile(crx_path.Append(FILE_PATH_LITERAL("psst.json")),
                                kPsstJson));
    ASSERT_TRUE(base::WriteFile(
        crx_path.Append(FILE_PATH_LITERAL("manifest.json")), kPsstCrxManifest));

    ASSERT_NO_FATAL_FAILURE(
        WritePsstSiteScripts(crx_path, "a", "a.test", "a_test"));
    ASSERT_NO_FATAL_FAILURE(
        WritePsstSiteScripts(crx_path, "b", "b.test", "b_test"));

    base::test::TestFuture<std::string, std::vector<PsstRule>> rules_loaded;
    PsstRuleRegistry::GetInstance()->LoadRules(
        crx_path,
        rules_loaded
            .GetCallback<const std::string&, const std::vector<PsstRule>&>());
    ASSERT_TRUE(rules_loaded.Wait());
  }

  // Writes the user/policy scripts for a PSST rule named `site_name` (e.g.
  // "a"), matching pages on `host` (e.g. "a.test") whose test data files are
  // named "`file_prefix`_0.html", "`file_prefix`_1.html", etc.
  void WritePsstSiteScripts(const base::FilePath& crx_path,
                            const std::string& site_name,
                            const std::string& host,
                            const std::string& file_prefix) {
    const base::FilePath script_path =
        crx_path.Append(FILE_PATH_LITERAL("scripts"))
            .AppendASCII(site_name);
    ASSERT_TRUE(base::CreateDirectory(script_path));
    ASSERT_TRUE(base::WriteFile(
        script_path.Append(FILE_PATH_LITERAL("user.js")),
        base::ReplaceStringPlaceholders(
            kPsstCrxUserScriptTemplate,
            {base::NumberToString(https_server_.port()), host, file_prefix},
            nullptr)));
    ASSERT_TRUE(
        base::WriteFile(script_path.Append(FILE_PATH_LITERAL("policy.js")),
                        kPsstCrxPolicyScriptTemplate));
  }

  void TearDownOnMainThread() override {
    // Ensure all pending tasks are completed before teardown
    psst_settings_service_ = nullptr;
    profile_ = nullptr;
    PlatformBrowserTest::TearDownOnMainThread();
  }

  PrefService* GetPrefs() {
    return chrome_test_utils::GetProfile(this)->GetPrefs();
  }

  net::EmbeddedTestServer& GetEmbeddedTestServer() { return https_server_; }

  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  PsstSettingsService* GetPsstSettingsService() {
    return psst_settings_service_;
  }

  content::WebContents* WaitForAndGetDialogWebContents(
      content::CreateAndLoadWebContentsObserver& new_web_contents_observer) {
    int iterations_count = 5;
    GURL current_url;
    content::WebContents* dialog_wc = nullptr;
    do {
      if (--iterations_count <= 0) {
        break;
      }
      dialog_wc = new_web_contents_observer.Wait();
      if (dialog_wc) {
        current_url = dialog_wc->GetLastCommittedURL();
      }
    } while (dialog_wc && (!current_url.SchemeIs(kExpectedSchema) ||
                           current_url.host() != kExpectedHost));
    return dialog_wc;
  }

  bool AcceptModalDialog(content::WebContents* dialog_wc,
                         const std::string& site_name,
                         const std::vector<std::string>& perform_for_uids) {
    if (!dialog_wc) {
      return false;
    }

    auto* dialog_ui =
        dialog_wc->GetWebUI()->GetController()->GetAs<BravePsstDialogUI>();
    if (!dialog_ui) {
      return false;
    }

    if (dialog_ui->psst_consent_handler_) {
      dialog_ui->psst_consent_handler_->PerformPrivacyTuning(perform_for_uids);
      return true;
    }

    return false;
  }

  bool CloseModalDialog(content::WebContents* dialog_wc) {
    auto* dialog_ui =
        dialog_wc->GetWebUI()->GetController()->GetAs<BravePsstDialogUI>();
    if (!dialog_ui) {
      return false;
    }

    dialog_ui->Close();
    return true;
  }

  // Simulates clicking the Cancel button in the consent/progress dialog by
  // invoking the same mojo call the WebUI's `api.closeDialog` triggers.
  bool CancelModalDialog(content::WebContents* dialog_wc) {
    if (!dialog_wc) {
      return false;
    }

    auto* dialog_ui =
        dialog_wc->GetWebUI()->GetController()->GetAs<BravePsstDialogUI>();
    if (!dialog_ui) {
      return false;
    }

    if (dialog_ui->psst_consent_handler_) {
      dialog_ui->psst_consent_handler_->CloseDialog();
      return true;
    }

    return false;
  }

  // Returns the PSST location bar page action icon view for the active browser
  // window, or nullptr if it can't be resolved.
  IconLabelBubbleView* GetPsstPageActionView() {
    return GetPsstPageActionViewForBrowser(browser());
  }

  // Returns the PSST location bar page action icon view for `target_browser`,
  // or nullptr if it can't be resolved.
  IconLabelBubbleView* GetPsstPageActionViewForBrowser(
      BrowserWindowInterface* target_browser) {
    auto* const browser_view =
        BrowserView::GetBrowserViewForBrowser(target_browser);
    if (!browser_view) {
      return nullptr;
    }
    return static_cast<page_actions::PageActionView*>(
        browser_view->toolbar_button_provider()->GetPageActionViewInterface(
            kActionShowPsstIcon));
  }

  // Navigates `otr_browser`'s active tab to a PSST-matching URL and verifies
  // that PSST is entirely absent: no tab helper, no infobar and no location bar
  // page action.
  void ExpectPsstUnavailableInOffTheRecordBrowser(
      BrowserWindowInterface* otr_browser) {
    ASSERT_TRUE(otr_browser);
    ASSERT_TRUE(otr_browser->GetProfile()->IsOffTheRecord());

    content::WebContents* const otr_web_contents =
        otr_browser->tab_strip_model()->GetActiveWebContents();
    ASSERT_TRUE(otr_web_contents);

    const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
    ASSERT_TRUE(content::NavigateToURL(otr_web_contents, url));

    auto* const tab_interface =
        tabs::TabInterface::GetFromContents(otr_web_contents);
    ASSERT_TRUE(tab_interface);
    EXPECT_FALSE(psst::PsstTabWebContentsObserver::From(tab_interface));

    auto* const otr_infobar_manager =
        infobars::ContentInfoBarManager::FromWebContents(otr_web_contents);
    ASSERT_TRUE(otr_infobar_manager);
    EXPECT_FALSE(GetPsstInfobar(otr_infobar_manager));

    // The PSST action item isn't registered for off-the-record windows, so the
    // location bar has no view for it at all, not even a hidden one.
    EXPECT_FALSE(GetPsstPageActionViewForBrowser(otr_browser));
  }

  // Navigates to `url` and waits for the PSST icon to appear in the location
  // bar.
  void NavigateAndWaitForPsstIconVisible(const GURL& url) {
    IconLabelBubbleView* const psst_view = GetPsstPageActionView();
    ASSERT_TRUE(psst_view);
    // The icon starts hidden and only appears as a result of the navigation.
    ASSERT_FALSE(psst_view->GetVisible());

    ASSERT_TRUE(content::NavigateToURL(web_contents(), url));

    // The icon appears once the PSST user script detects a matching rule.
    ASSERT_TRUE(base::test::RunUntil([&]() {
      views::test::RunScheduledLayout(psst_view);
      return psst_view->GetVisible();
    }));
  }

  // Navigates to `url`, waits for the PSST icon to appear in the location bar,
  // then clicks it with the specified `event_flags` to open its context menu
  // and waits for the menu to appear, or opens the consent dialog and waits
  // for it to appear. For a left-click, the opened consent dialog's WebContents
  // is returned via `dialog_wc_out` when provided.
  // Passing `infobar_observer` makes it wait for infobar appearing
  void NavigateAndClickOnPsstLocationBarIcon(
      const GURL& url,
      ui::EventFlags event_flags,
      content::WebContents** dialog_wc_out = nullptr,
      InfobarObserver* infobar_observer = nullptr) {
    ASSERT_TRUE(event_flags == ui::EF_RIGHT_MOUSE_BUTTON ||
                event_flags == ui::EF_LEFT_MOUSE_BUTTON);

    actions::ActionItem* const action =
        actions::ActionManager::Get().FindAction(
            kActionShowPsstIcon,
            BrowserActions::From(browser())->root_action_item());
    ASSERT_TRUE(action);

    ASSERT_NO_FATAL_FAILURE(NavigateAndWaitForPsstIconVisible(url));
    if (infobar_observer) {
      infobar_observer->WaitForInfobarAdded();
    }

    IconLabelBubbleView* const psst_view = GetPsstPageActionView();
    ASSERT_TRUE(psst_view);
    ASSERT_FALSE(action->GetIsShowingBubble());

    // Start observing for the consent dialog's WebContents before clicking, so
    // we don't miss its creation in the left-click case.
    content::CreateAndLoadWebContentsObserver new_web_contents_observer;

    // A right-click opens the context menu; a left-click opens the consent
    // dialog.
    const gfx::Point click_location = psst_view->GetLocalBounds().CenterPoint();
    const ui::MouseEvent click_event(
        ui::EventType::kMousePressed, click_location, click_location,
        ui::EventTimeForNow(), event_flags, event_flags);
    views::test::ButtonTestApi(views::Button::AsButton(psst_view))
        .NotifyClick(click_event);
    if (event_flags & ui::EF_RIGHT_MOUSE_BUTTON) {
      // Wait for the context menu to open.
      ASSERT_TRUE(
          base::test::RunUntil([&]() { return action->GetIsShowingBubble(); }));
    } else {
      // Wait for the consent dialog to open.
      auto* dialog_wc =
          WaitForAndGetDialogWebContents(new_web_contents_observer);
      ASSERT_TRUE(dialog_wc);
      WaitForPsstDialogUIReady(dialog_wc);
      if (dialog_wc_out) {
        *dialog_wc_out = dialog_wc;
      }
    }
  }

  // Right-clicks the already-visible PSST location bar icon to open its
  // context menu, without performing any navigation, and waits for the menu
  // to appear. Returns the context menu's root MenuItemView, or nullptr on
  // failure.
  views::MenuItemView* RightClickPsstLocationBarIconAndWaitForMenu() {
    actions::ActionItem* const action =
        actions::ActionManager::Get().FindAction(
            kActionShowPsstIcon,
            BrowserActions::From(browser())->root_action_item());
    if (!action) {
      return nullptr;
    }

    IconLabelBubbleView* const psst_view = GetPsstPageActionView();
    if (!psst_view) {
      return nullptr;
    }

    const gfx::Point click_location = psst_view->GetLocalBounds().CenterPoint();
    const ui::MouseEvent click_event(
        ui::EventType::kMousePressed, click_location, click_location,
        ui::EventTimeForNow(), ui::EF_RIGHT_MOUSE_BUTTON,
        ui::EF_RIGHT_MOUSE_BUTTON);
    views::test::ButtonTestApi(views::Button::AsButton(psst_view))
        .NotifyClick(click_event);
    if (!base::test::RunUntil([&]() { return action->GetIsShowingBubble(); })) {
      return nullptr;
    }

    return GetActiveContextMenuRoot();
  }

  // Waits for the PSST context menu to close.
  void WaitForPsstContextMenuClosed() {
    actions::ActionItem* const action =
        actions::ActionManager::Get().FindAction(
            kActionShowPsstIcon,
            BrowserActions::From(browser())->root_action_item());
    ASSERT_TRUE(action);
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return !action->GetIsShowingBubble(); }));
  }

  // Waits for the PSST icon to be hidden from the location bar.
  void WaitForPsstIconHidden() {
    IconLabelBubbleView* const psst_view = GetPsstPageActionView();
    ASSERT_TRUE(psst_view);
    ASSERT_TRUE(base::test::RunUntil([&]() {
      views::test::RunScheduledLayout(psst_view);
      return !psst_view->GetVisible();
    }));
  }

  void WaitForPsstDialogUIReady(content::WebContents* dialog_wc) {
    ASSERT_TRUE(dialog_wc);
    auto* dialog_ui =
        dialog_wc->GetWebUI()->GetController()->GetAs<BravePsstDialogUI>();
    ASSERT_TRUE(dialog_ui);
    // Wait for the Mojo PsstConsentFactory::CreatePsstConsentHandler call from
    // the WebUI JavaScript to complete before interacting with the handler.
    ASSERT_TRUE(base::test::RunUntil(
        [dialog_ui]() { return dialog_ui->psst_consent_handler_ != nullptr; }));
  }

  // Clicks the OK button to accept `infobar` and continue the flow, so that
  // BraveConfirmInfoBar::OkButtonPressed() closes the infobar as it would in
  // production. The PSST infobar is a BraveConfirmInfoBar (PsstInfoBar), not
  // upstream's ConfirmInfoBar.
  void ClickInfobarOkButton(infobars::InfoBar* infobar) {
    views::test::ButtonTestApi(
        static_cast<BraveConfirmInfoBar*>(infobar)->ok_button_for_testing())
        .NotifyClick(ui::MouseEvent(ui::EventType::kMousePressed, gfx::Point(),
                                    gfx::Point(), base::TimeTicks(),
                                    ui::EF_LEFT_MOUSE_BUTTON,
                                    ui::EF_LEFT_MOUSE_BUTTON));
  }

  // Clicks the close ("x") button on `infobar`, so that
  // BraveConfirmInfoBar::CloseButtonPressed() calls
  // delegate()->InfoBarDismissed() and removes the infobar as it would in
  // production. The PSST infobar is a BraveConfirmInfoBar (PsstInfoBar), not
  // upstream's InfoBarView.
  void ClickInfobarCloseButton(infobars::InfoBar* infobar) {
    views::test::ButtonTestApi(
        views::Button::AsButton(static_cast<BraveConfirmInfoBar*>(infobar)
                                    ->close_button_for_testing()))
        .NotifyClick(ui::MouseEvent(ui::EventType::kMousePressed, gfx::Point(),
                                    gfx::Point(), base::TimeTicks(),
                                    ui::EF_LEFT_MOUSE_BUTTON,
                                    ui::EF_LEFT_MOUSE_BUTTON));
  }

 protected:
  raw_ptr<Profile> profile_;
  raw_ptr<PsstSettingsService> psst_settings_service_ = nullptr;
  base::ScopedTempDir component_dir_;
  net::EmbeddedTestServer https_server_;
  base::test::ScopedFeatureList feature_list_;
  base::ScopedTempDir install_dir_;
};

IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       StartScriptHandlerBothScriptsExecuted) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);
  EXPECT_EQ(GetPrefs()->GetBoolean(prefs::kPsstEnabled), true);

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");

  infobars::ContentInfoBarManager* manager =
      infobars::ContentInfoBarManager::FromWebContents(web_contents());
  InfobarObserver infobar_observer(
      manager, infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);
  content::CreateAndLoadWebContentsObserver new_web_contents_observer;

  std::vector<std::u16string> user_script_messages;
  std::vector<std::u16string> policy_script_messages;
  PsstWebContentsConsoleObserver console_observer(
      web_contents(),
      {base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_0.html")}),
       base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_1.html")}),
       base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_2.html")})},
      {base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_0.html")}),
       base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_1.html")}),
       base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_2.html")})});

  ASSERT_TRUE(content::NavigateToURL(web_contents(), url));
  infobar_observer.WaitForInfobarAdded();

  auto infobar =
      std::ranges::find_if(manager->infobars(), [](infobars::InfoBar* infobar) {
        return infobar->GetIdentifier() ==
               infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE;
      });
  ASSERT_TRUE(infobar != manager->infobars().end());
  auto* confirm_delegate = (*infobar)->delegate()->AsConfirmInfoBarDelegate();
  ASSERT_TRUE(confirm_delegate);
  EXPECT_EQ(confirm_delegate->GetIdentifier(),
            infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);

  ClickInfobarOkButton(*infobar);
  ASSERT_TRUE(infobar_observer.WaitForInfobarRemoved());

  auto* dialog_wc = WaitForAndGetDialogWebContents(new_web_contents_observer);
  ASSERT_TRUE(dialog_wc);

  // Wait for the Mojo PsstConsentFactory::CreatePsstConsentHandler call from
  // the WebUI JavaScript to complete before interacting with the handler.
  WaitForPsstDialogUIReady(dialog_wc);

  const std::vector<std::string> perform_uids = {"1", "2"};
  ASSERT_TRUE(AcceptModalDialog(
      dialog_wc, url::Origin::Create(url).GetURL().spec(), perform_uids));

  // Wait for the console messages to make sure that both scripts are executed
  // for each loaded page
  ASSERT_TRUE(console_observer.Wait());
  EXPECT_TRUE(console_observer.CheckMessages());

  // Check PSST settings are applied
  auto psst_website_settings = GetPsstSettingsService()->GetPsstWebsiteSettings(
      url::Origin::Create(url), kASiteSignedInUserId);
  ASSERT_TRUE(psst_website_settings);
  EXPECT_EQ(psst_website_settings->consent_status, ConsentStatus::kAllow);
  EXPECT_EQ(psst_website_settings->user_id, kASiteSignedInUserId);
  EXPECT_EQ(psst_website_settings->uids_to_perform, perform_uids);
  ASSERT_TRUE(CloseModalDialog(dialog_wc));
}

IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       DeclineInfobarOnlyUserScriptExecuted) {
  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");

  infobars::ContentInfoBarManager* manager =
      infobars::ContentInfoBarManager::FromWebContents(web_contents());

  InfobarObserver infobar_observer(
      manager, infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);
  PsstWebContentsConsoleObserver console_observer(
      web_contents(),
      {base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_0.html")})},
      {});
  ASSERT_TRUE(content::NavigateToURL(web_contents(), url));
  ASSERT_TRUE(infobar_observer.WaitForInfobarAdded());
  auto* psst_infobar = GetPsstInfobar(manager);
  ASSERT_TRUE(psst_infobar);
  auto* confirm_delegate = psst_infobar->delegate()->AsConfirmInfoBarDelegate();
  ASSERT_TRUE(confirm_delegate);
  EXPECT_EQ(confirm_delegate->GetIdentifier(),
            infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);
  // Dismissing the infobar disables PSST, which in turn removes the infobar.
  ClickInfobarCloseButton(psst_infobar);
  ASSERT_TRUE(infobar_observer.WaitForInfobarRemoved());
  EXPECT_FALSE(GetPsstInfobar(manager));

  // Wait for console message only from user script
  ASSERT_TRUE(console_observer.Wait());
  EXPECT_TRUE(console_observer.CheckMessages());
  EXPECT_TRUE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));
}

IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       DismissingInfobarSuppressesItForAllSitesForThirtyDays) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);

  const GURL url_a = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  const GURL url_b = GetEmbeddedTestServer().GetURL("b.test", "/b_test_0.html");

  infobars::ContentInfoBarManager* manager =
      infobars::ContentInfoBarManager::FromWebContents(web_contents());
  InfobarObserver infobar_observer(
      manager, infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);

  // 1. First visit to site a: the infobar is shown, then the user dismisses
  // it via the close button.
  ASSERT_TRUE(content::NavigateToURL(web_contents(), url_a));
  ASSERT_TRUE(infobar_observer.WaitForInfobarAdded());
  auto* psst_infobar = GetPsstInfobar(manager);
  ASSERT_TRUE(psst_infobar);
  ClickInfobarCloseButton(psst_infobar);
  ASSERT_TRUE(infobar_observer.WaitForInfobarRemoved());
  EXPECT_TRUE(GetPsstSettingsService()->IsInfobarDismissalSuppressed());

  // 2. A different PSST-supported site's infobar is also suppressed right
  // after the dismissal: the suppression applies globally, not just to the
  // dismissed site.
  {
    PsstWebContentsConsoleObserver b_console_observer(
        web_contents(),
        {base::StrCat(
            {kUserScriptLogPrefix,
             CreateTestUtf16URL(https_server_, "b.test", "/b_test_0.html")})},
        {});
    ASSERT_TRUE(content::NavigateToURL(web_contents(), url_b));
    ASSERT_TRUE(b_console_observer.Wait());
    EXPECT_TRUE(b_console_observer.CheckMessages());
    EXPECT_FALSE(GetPsstInfobar(manager));
  }

  // 3. Just shy of 30 days after the dismissal, the infobar is still
  // suppressed for site b.
  GetPrefs()->SetTime(prefs::kPsstInfobarLastDismissedTime,
                      base::Time::Now() - base::Days(29));
  ASSERT_TRUE(GetPsstSettingsService()->IsInfobarDismissalSuppressed());
  {
    PsstWebContentsConsoleObserver b_console_observer(
        web_contents(),
        {base::StrCat(
            {kUserScriptLogPrefix,
             CreateTestUtf16URL(https_server_, "b.test", "/b_test_0.html")})},
        {});
    ASSERT_TRUE(content::NavigateToURL(web_contents(), url_b));
    ASSERT_TRUE(b_console_observer.Wait());
    EXPECT_TRUE(b_console_observer.CheckMessages());
    EXPECT_FALSE(GetPsstInfobar(manager));
  }

  // 4. Once 30 days have passed since the dismissal, the infobar is shown
  // again for site b.
  GetPrefs()->SetTime(prefs::kPsstInfobarLastDismissedTime,
                      base::Time::Now() - base::Days(30));
  ASSERT_FALSE(GetPsstSettingsService()->IsInfobarDismissalSuppressed());
  ASSERT_TRUE(content::NavigateToURL(web_contents(), url_b));
  ASSERT_TRUE(infobar_observer.WaitForInfobarAdded());
  EXPECT_TRUE(GetPsstInfobar(manager));
}

IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       ReviewingSuggestionsSuppressesInfobarForThatOriginOnly) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);

  const GURL url_a = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  const GURL url_b = GetEmbeddedTestServer().GetURL("b.test", "/b_test_0.html");

  infobars::ContentInfoBarManager* manager =
      infobars::ContentInfoBarManager::FromWebContents(web_contents());
  InfobarObserver infobar_observer(
      manager, infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);
  content::CreateAndLoadWebContentsObserver new_web_contents_observer;

  // 1. First visit to site a: the infobar is shown.
  ASSERT_TRUE(content::NavigateToURL(web_contents(), url_a));
  ASSERT_TRUE(infobar_observer.WaitForInfobarAdded());

  // 2. Click "Review suggestions" to open the consent dialog, then cancel it
  // without applying any changes.
  auto* psst_infobar = GetPsstInfobar(manager);
  ASSERT_TRUE(psst_infobar);
  ClickInfobarOkButton(psst_infobar);
  ASSERT_TRUE(infobar_observer.WaitForInfobarRemoved());

  auto* dialog_wc = WaitForAndGetDialogWebContents(new_web_contents_observer);
  ASSERT_TRUE(dialog_wc);
  WaitForPsstDialogUIReady(dialog_wc);
  DialogCloseObserver dialog_close_observer(dialog_wc);
  ASSERT_TRUE(CancelModalDialog(dialog_wc));
  dialog_close_observer.Wait();
  ASSERT_NO_FATAL_FAILURE(WaitForPsstIconHidden());

  // Opening the dialog records the review suggestion for site a, regardless
  // of the later cancellation.
  EXPECT_EQ(GetPsstSettingsService()->GetInfobarReviewSuggestionsCount(
                url::Origin::Create(url_a)),
            1);

  // 3. Visiting site a again does not show the infobar: reviewing the
  // suggestions once is enough to suppress it for that origin.
  PsstWebContentsConsoleObserver a_revisit_console_observer(
      web_contents(),
      {base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_0.html")})},
      {});
  ASSERT_TRUE(content::NavigateToURL(web_contents(), url_a));
  ASSERT_TRUE(a_revisit_console_observer.Wait());
  EXPECT_TRUE(a_revisit_console_observer.CheckMessages());
  EXPECT_FALSE(GetPsstInfobar(manager));

  // 4. A different PSST-supported site is unaffected and still shows the
  // infobar on its first visit.
  ASSERT_TRUE(content::NavigateToURL(web_contents(), url_b));
  ASSERT_TRUE(infobar_observer.WaitForInfobarAdded());
  EXPECT_TRUE(GetPsstInfobar(manager));
}

IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       StartScriptHandlerBothScriptsExecuted_SkipOneTarget) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);
  EXPECT_EQ(GetPrefs()->GetBoolean(prefs::kPsstEnabled), true);

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");

  infobars::ContentInfoBarManager* manager =
      infobars::ContentInfoBarManager::FromWebContents(web_contents());
  content::CreateAndLoadWebContentsObserver new_web_contents_observer;

  std::vector<std::u16string> user_script_messages;
  std::vector<std::u16string> policy_script_messages;
  PsstWebContentsConsoleObserver console_observer(
      web_contents(),
      {base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_0.html")}),
       base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_1.html")})},
      {base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_0.html")}),
       base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_1.html")})});

  InfobarObserver infobar_observer(
      manager, infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);
  ASSERT_TRUE(content::NavigateToURL(web_contents(), url));
  infobar_observer.WaitForInfobarAdded();

  auto infobar =
      std::ranges::find_if(manager->infobars(), [](infobars::InfoBar* infobar) {
        return infobar->GetIdentifier() ==
               infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE;
      });
  ASSERT_TRUE(infobar != manager->infobars().end());
  auto* confirm_delegate = (*infobar)->delegate()->AsConfirmInfoBarDelegate();
  ASSERT_TRUE(confirm_delegate);
  EXPECT_EQ(confirm_delegate->GetIdentifier(),
            infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);

  ClickInfobarOkButton(*infobar);

  auto* dialog_wc = WaitForAndGetDialogWebContents(new_web_contents_observer);
  ASSERT_TRUE(dialog_wc);

  DialogCloseObserver dialog_close_observer(dialog_wc);

  const std::vector<std::string> perform_uids = {"1"};

  WaitForPsstDialogUIReady(dialog_wc);

  // Accept dialog and mark one item as unchecked
  ASSERT_TRUE(AcceptModalDialog(
      dialog_wc, url::Origin::Create(url).GetURL().spec(), perform_uids));
  ASSERT_TRUE(console_observer.Wait());

  ASSERT_TRUE(CloseModalDialog(dialog_wc));
  EXPECT_TRUE(console_observer.CheckMessages());

  dialog_close_observer.Wait();
  auto psst_website_settings = GetPsstSettingsService()->GetPsstWebsiteSettings(
      url::Origin::Create(url), kASiteSignedInUserId);
  ASSERT_TRUE(psst_website_settings);
  EXPECT_EQ(psst_website_settings->consent_status, ConsentStatus::kAllow);
  EXPECT_EQ(psst_website_settings->user_id, kASiteSignedInUserId);
  EXPECT_EQ(psst_website_settings->uids_to_perform, perform_uids);
}

// The dialog page fetches the site's settings through its Mojo handler and
// lists them.
IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       DialogListsTheSiteSettings) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");

  infobars::ContentInfoBarManager* manager =
      infobars::ContentInfoBarManager::FromWebContents(web_contents());
  InfobarObserver infobar_observer(
      manager, infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);
  content::CreateAndLoadWebContentsObserver new_web_contents_observer;

  ASSERT_TRUE(content::NavigateToURL(web_contents(), url));
  infobar_observer.WaitForInfobarAdded();

  auto infobar =
      std::ranges::find_if(manager->infobars(), [](infobars::InfoBar* infobar) {
        return infobar->GetIdentifier() ==
               infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE;
      });
  ASSERT_TRUE(infobar != manager->infobars().end());
  ClickInfobarOkButton(*infobar);

  auto* dialog_wc = WaitForAndGetDialogWebContents(new_web_contents_observer);
  ASSERT_TRUE(dialog_wc);
  WaitForPsstDialogUIReady(dialog_wc);

  ASSERT_TRUE(base::test::RunUntil([dialog_wc]() {
    return content::EvalJs(dialog_wc,
                           "document.body.innerText.includes('a_test_1.html')"
                           " && document.body.innerText.includes("
                           "'a_test_2.html')")
        .ExtractBool();
  }));
}

// The PSST icon appears in the location bar after navigating to a matching
// site, and selecting "Don't show for this site" from its context menu blocks
// PSST for that origin and hides the icon.
IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       LocationBarIconContextMenuDontShowForThisSite) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  ASSERT_NO_FATAL_FAILURE(
      NavigateAndClickOnPsstLocationBarIcon(url, ui::EF_RIGHT_MOUSE_BUTTON));

  views::MenuItemView* const root = GetActiveContextMenuRoot();
  ASSERT_TRUE(root);
  // Both context menu items are present.
  EXPECT_TRUE(root->GetMenuItemByID(IDC_PSST_DONT_SHOW_FOR_THIS_SITE));
  EXPECT_TRUE(root->GetMenuItemByID(IDC_PSST_DISABLE_PRIVACY_SETTINGS_TUNING));

  views::MenuItemView* const dont_show_item =
      root->GetMenuItemByID(IDC_PSST_DONT_SHOW_FOR_THIS_SITE);
  ASSERT_TRUE(dont_show_item);
  ASSERT_NO_FATAL_FAILURE(AcceptContextMenuItem(dont_show_item));

  ASSERT_NO_FATAL_FAILURE(WaitForPsstContextMenuClosed());
  ASSERT_NO_FATAL_FAILURE(WaitForPsstIconHidden());

  // PSST is blocked for this origin.
  auto psst_website_settings = GetPsstSettingsService()->GetPsstWebsiteSettings(
      url::Origin::Create(url), kASiteSignedInUserId);
  ASSERT_TRUE(psst_website_settings);
  EXPECT_EQ(psst_website_settings->consent_status, ConsentStatus::kBlock);

  // PSST remains globally enabled - only this site was opted out.
  EXPECT_TRUE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));
}

// The PSST icon appears in the location bar after navigating to a matching
// site, and selecting "Disable privacy settings tuning" from its context menu
// disables PSST globally and hides the icon.
IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       LocationBarIconContextMenuDisablePrivacySettingsTuning) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);
  ASSERT_TRUE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  ASSERT_NO_FATAL_FAILURE(
      NavigateAndClickOnPsstLocationBarIcon(url, ui::EF_RIGHT_MOUSE_BUTTON));

  views::MenuItemView* const root = GetActiveContextMenuRoot();
  ASSERT_TRUE(root);
  views::MenuItemView* const disable_item =
      root->GetMenuItemByID(IDC_PSST_DISABLE_PRIVACY_SETTINGS_TUNING);
  ASSERT_TRUE(disable_item);
  ASSERT_NO_FATAL_FAILURE(AcceptContextMenuItem(disable_item));

  ASSERT_NO_FATAL_FAILURE(WaitForPsstContextMenuClosed());
  ASSERT_NO_FATAL_FAILURE(WaitForPsstIconHidden());

  // PSST is disabled globally.
  EXPECT_FALSE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));
}

// The PSST icon appears in the location bar after navigating to a matching
// site, and turning off the PSST pref while the page stays loaded hides the
// icon.
IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       LocationBarIconHiddenWhenPsstPrefDisabled) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);
  ASSERT_TRUE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  ASSERT_NO_FATAL_FAILURE(NavigateAndWaitForPsstIconVisible(url));

  // Disabling PSST refreshes the icon state without a navigation.
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, false);

  ASSERT_NO_FATAL_FAILURE(WaitForPsstIconHidden());
}

// Regression test for https://github.com/brave/brave-browser/issues/59666:
// the PSST icon must be hidden after the tab navigates to a site with no
// matching PSST rule. No PSST script runs on such a page, so the navigation
// itself has to reset the icon.
IN_PROC_BROWSER_TEST_F(
    PsstTabWebContentsObserverBrowserTest,
    LocationBarIconHiddenWhenNavigatingAwayFromApplicableSite) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);
  ASSERT_TRUE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  ASSERT_NO_FATAL_FAILURE(NavigateAndWaitForPsstIconVisible(url));

  const GURL unrelated_url =
      GetEmbeddedTestServer().GetURL("c.test", "/title1.html");
  ASSERT_TRUE(content::NavigateToURL(web_contents(), unrelated_url));

  ASSERT_NO_FATAL_FAILURE(WaitForPsstIconHidden());
}

IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       LocationBarIconLeftClickShowsConsentDialog) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);
  ASSERT_TRUE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  ASSERT_NO_FATAL_FAILURE(
      NavigateAndClickOnPsstLocationBarIcon(url, ui::EF_LEFT_MOUSE_BUTTON));
}

// After navigating to the initial page and left-clicking the PSST location bar
// icon, hiding the opened infobar, accepting the consent dialog runs both
// scripts across all task pages, applies the PSST settings, and navigates the
// tab back to the initial page where tuning started.
IN_PROC_BROWSER_TEST_F(
    PsstTabWebContentsObserverBrowserTest,
    LocationBarIconLeftClickAppliesSettingsAndReturnsToPage) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);
  ASSERT_TRUE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  infobars::ContentInfoBarManager* manager =
      infobars::ContentInfoBarManager::FromWebContents(web_contents());

  // Observe both scripts running across the initial page and each task page.
  PsstWebContentsConsoleObserver console_observer(
      web_contents(),
      {base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_0.html")}),
       base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_1.html")}),
       base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_2.html")})},
      {base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_0.html")}),
       base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_1.html")}),
       base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "/a_test_2.html")})});

  InfobarObserver infobar_observer(
      manager, infobars::InfoBarDelegate::BRAVE_PSST_INFOBAR_DELEGATE);
  content::WebContents* dialog_wc = nullptr;
  ASSERT_NO_FATAL_FAILURE(NavigateAndClickOnPsstLocationBarIcon(
      url, ui::EF_LEFT_MOUSE_BUTTON, &dialog_wc, &infobar_observer));
  ASSERT_TRUE(dialog_wc);
  // Ensure the infobar is dismissed when the omnibar icon is left-clicked.
  infobar_observer.WaitForInfobarRemoved();

  const std::vector<std::string> perform_uids = {"1", "2"};
  ASSERT_TRUE(AcceptModalDialog(
      dialog_wc, url::Origin::Create(url).GetURL().spec(), perform_uids));

  // Both scripts ran on every page, confirming all tasks were processed.
  ASSERT_TRUE(console_observer.Wait());
  EXPECT_TRUE(console_observer.CheckMessages());

  // Once tuning completes, the tab returns to the initial page.
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return web_contents()->GetLastCommittedURL() == url; }));

  // PSST settings are applied for the signed-in user on this origin.
  auto psst_website_settings = GetPsstSettingsService()->GetPsstWebsiteSettings(
      url::Origin::Create(url), kASiteSignedInUserId);
  ASSERT_TRUE(psst_website_settings);
  EXPECT_EQ(psst_website_settings->consent_status, ConsentStatus::kAllow);
  EXPECT_EQ(psst_website_settings->user_id, kASiteSignedInUserId);
  EXPECT_EQ(psst_website_settings->uids_to_perform, perform_uids);

  ASSERT_TRUE(CloseModalDialog(dialog_wc));
}

// Regression test for https://github.com/brave/brave-browser/issues/59223:
// clicking Cancel after starting the PSST flow must stop the flow and close
// the consent dialog, instead of leaving the flow running.
IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       LocationBarIconLeftClickCancelDuringFlowStopsFlow) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);
  ASSERT_TRUE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");

  content::WebContents* dialog_wc = nullptr;
  ASSERT_NO_FATAL_FAILURE(NavigateAndClickOnPsstLocationBarIcon(
      url, ui::EF_LEFT_MOUSE_BUTTON, &dialog_wc));
  ASSERT_TRUE(dialog_wc);

  DialogCloseObserver dialog_close_observer(dialog_wc);

  // Click Apply to start the flow, then immediately click Cancel, before
  // pumping the message loop again, so the cancellation is guaranteed to run
  // ahead of any in-flight script response that could otherwise navigate the
  // tab to the next task page.
  const std::vector<std::string> perform_uids = {"1", "2"};
  ASSERT_TRUE(AcceptModalDialog(
      dialog_wc, url::Origin::Create(url).GetURL().spec(), perform_uids));
  ASSERT_TRUE(CancelModalDialog(dialog_wc));

  // The dialog closes and the location bar icon hides as part of the same
  // cancellation.
  dialog_close_observer.Wait();
  ASSERT_NO_FATAL_FAILURE(WaitForPsstIconHidden());

  // The flow was cancelled before the tab could navigate to any task page.
  EXPECT_EQ(web_contents()->GetLastCommittedURL(), url);
}

// Regression test for https://github.com/brave/brave-browser/issues/59223:
// selecting "Don't show for this site" from the context menu after starting
// the PSST flow must stop the flow and close the consent dialog, instead of
// leaving the flow running and letting it navigate to a task page.
IN_PROC_BROWSER_TEST_F(
    PsstTabWebContentsObserverBrowserTest,
    LocationBarIconContextMenuDontShowForThisSiteDuringFlowStopsFlow) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");

  content::WebContents* dialog_wc = nullptr;
  ASSERT_NO_FATAL_FAILURE(NavigateAndClickOnPsstLocationBarIcon(
      url, ui::EF_LEFT_MOUSE_BUTTON, &dialog_wc));
  ASSERT_TRUE(dialog_wc);

  DialogCloseObserver dialog_close_observer(dialog_wc);

  // Open the context menu before starting the flow, so the item can be
  // selected synchronously as soon as the flow starts.
  views::MenuItemView* const root =
      RightClickPsstLocationBarIconAndWaitForMenu();
  ASSERT_TRUE(root);
  views::MenuItemView* const dont_show_item =
      root->GetMenuItemByID(IDC_PSST_DONT_SHOW_FOR_THIS_SITE);
  ASSERT_TRUE(dont_show_item);

  // Click Apply to start the flow, then immediately select the context menu
  // item, before pumping the message loop again, so the cancellation is
  // guaranteed to run ahead of any in-flight policy script response that
  // could otherwise navigate the tab to the next task page.
  const std::vector<std::string> perform_uids = {"1", "2"};
  ASSERT_TRUE(AcceptModalDialog(
      dialog_wc, url::Origin::Create(url).GetURL().spec(), perform_uids));
  ASSERT_NO_FATAL_FAILURE(AcceptContextMenuItem(dont_show_item));

  // The dialog closes and the location bar icon hides as part of the same
  // cancellation.
  dialog_close_observer.Wait();
  ASSERT_NO_FATAL_FAILURE(WaitForPsstIconHidden());

  // The flow was cancelled before the tab could navigate to any task page.
  EXPECT_EQ(web_contents()->GetLastCommittedURL(), url);

  // PSST is blocked for this origin.
  auto psst_website_settings = GetPsstSettingsService()->GetPsstWebsiteSettings(
      url::Origin::Create(url), kASiteSignedInUserId);
  ASSERT_TRUE(psst_website_settings);
  EXPECT_EQ(psst_website_settings->consent_status, ConsentStatus::kBlock);
}

// Regression test for https://github.com/brave/brave-browser/issues/59223:
// selecting "Disable privacy settings tuning" from the context menu after
// starting the PSST flow must stop the flow and close the consent dialog,
// instead of leaving the flow running and letting it navigate to a task page.
IN_PROC_BROWSER_TEST_F(
    PsstTabWebContentsObserverBrowserTest,
    LocationBarIconContextMenuDisablePrivacySettingsTuningDuringFlowStopsFlow) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");

  content::WebContents* dialog_wc = nullptr;
  ASSERT_NO_FATAL_FAILURE(NavigateAndClickOnPsstLocationBarIcon(
      url, ui::EF_LEFT_MOUSE_BUTTON, &dialog_wc));
  ASSERT_TRUE(dialog_wc);

  DialogCloseObserver dialog_close_observer(dialog_wc);

  // Open the context menu before starting the flow, so the item can be
  // selected synchronously as soon as the flow starts.
  views::MenuItemView* const root =
      RightClickPsstLocationBarIconAndWaitForMenu();
  ASSERT_TRUE(root);
  views::MenuItemView* const disable_item =
      root->GetMenuItemByID(IDC_PSST_DISABLE_PRIVACY_SETTINGS_TUNING);
  ASSERT_TRUE(disable_item);

  // Click Apply to start the flow, then immediately select the context menu
  // item, before pumping the message loop again, so the cancellation is
  // guaranteed to run ahead of any in-flight policy script response that
  // could otherwise navigate the tab to the next task page.
  const std::vector<std::string> perform_uids = {"1", "2"};
  ASSERT_TRUE(AcceptModalDialog(
      dialog_wc, url::Origin::Create(url).GetURL().spec(), perform_uids));
  ASSERT_NO_FATAL_FAILURE(AcceptContextMenuItem(disable_item));

  // The dialog closes and the location bar icon hides as part of the same
  // cancellation.
  dialog_close_observer.Wait();
  ASSERT_NO_FATAL_FAILURE(WaitForPsstIconHidden());

  // The flow was cancelled before the tab could navigate to any task page.
  EXPECT_EQ(web_contents()->GetLastCommittedURL(), url);

  // PSST is disabled globally.
  EXPECT_FALSE(GetPrefs()->GetBoolean(prefs::kPsstEnabled));
}

// Regression test for https://github.com/brave/brave-browser/issues/58296:
// the consent dialog's background should track the browser's color mode
// instead of staying fixed.
IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       ConsentDialogBackgroundFollowsColorMode) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);

  const GURL url = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  auto* theme_service = ThemeServiceFactory::GetForProfile(profile_);
  ASSERT_TRUE(theme_service);

  // Opens the consent dialog under the given color scheme and sets both
  // the background color the dialog should be using (per the WebContents'
  // own color provider) and the color it actually rendered.
  auto open_dialog_and_get_colors =
      [&](ThemeService::BrowserColorScheme color_scheme,
          SkColor* expected_color_out, SkColor* actual_color_out) {
        theme_service->SetBrowserColorScheme(color_scheme);
        chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);

        content::WebContents* dialog_wc = nullptr;
        ASSERT_NO_FATAL_FAILURE(NavigateAndClickOnPsstLocationBarIcon(
            url, ui::EF_LEFT_MOUSE_BUTTON, &dialog_wc));
        ASSERT_TRUE(dialog_wc);

        *expected_color_out = dialog_wc->GetColorProvider().GetColor(
            color_scheme == ThemeService::BrowserColorScheme::kDark
                ? ui::kColorRefNeutral10
                : ui::kColorRefNeutral100);
        *actual_color_out = GetDialogBodyBackgroundColor(dialog_wc);

        DialogCloseObserver dialog_close_observer(dialog_wc);
        EXPECT_TRUE(CloseModalDialog(dialog_wc));
        dialog_close_observer.Wait();
      };

  SkColor light_expected;
  SkColor light_actual;
  SkColor dark_expected;
  SkColor dark_actual;
  ASSERT_NO_FATAL_FAILURE(
      open_dialog_and_get_colors(ThemeService::BrowserColorScheme::kLight,
                                 &light_expected, &light_actual));
  ASSERT_NO_FATAL_FAILURE(open_dialog_and_get_colors(
      ThemeService::BrowserColorScheme::kDark, &dark_expected, &dark_actual));

  EXPECT_EQ(light_actual, light_expected);
  EXPECT_EQ(dark_actual, dark_expected);

  // The background must actually change between color modes rather than
  // staying fixed.
  EXPECT_NE(light_actual, dark_actual);
}

// PSST is unavailable off-the-record, so opening a guest window must neither
// show any PSST UI nor crash while setting up the tab's features.
IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       NotAvailableInGuestProfile) {
  BrowserWindowInterface* const guest_browser = CreateGuestBrowser();
  ASSERT_TRUE(guest_browser);
  // The pref is on by default even where the feature can't run, so the profile
  // type is what has to be checked.
  EXPECT_TRUE(
      guest_browser->GetProfile()->GetPrefs()->GetBoolean(prefs::kPsstEnabled));

  ASSERT_NO_FATAL_FAILURE(
      ExpectPsstUnavailableInOffTheRecordBrowser(guest_browser));
}

// Same as above for incognito, which is the off-the-record profile of a regular
// profile rather than its own profile type.
IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       NotAvailableInIncognitoProfile) {
  ASSERT_NO_FATAL_FAILURE(
      ExpectPsstUnavailableInOffTheRecordBrowser(CreateIncognitoBrowser()));
}

// Regression test for https://github.com/brave/brave-browser/issues/59233
// (multi-tab PSST execution fix): the consent dialog's Mojo handler must stay
// bound to the tab that opened it (its initiator WebContents) rather than to
// whichever tab happens to be active in the browser.
IN_PROC_BROWSER_TEST_F(PsstTabWebContentsObserverBrowserTest,
                       ParallelPsstFlowsAcrossTabsRunIndependently) {
  GetPrefs()->SetBoolean(prefs::kPsstEnabled, true);

  const GURL url_a = GetEmbeddedTestServer().GetURL("a.test", "/a_test_0.html");
  const GURL url_b = GetEmbeddedTestServer().GetURL("b.test", "/b_test_0.html");

  PsstWebContentsConsoleObserver console_observer_a(
      web_contents(),
      {base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "a.test",
                                        "/a_test_0.html")}),
       base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "a.test",
                                        "/a_test_1.html")}),
       base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "a.test",
                                        "/a_test_2.html")})},
      {base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "a.test",
                                        "/a_test_0.html")}),
       base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "a.test",
                                        "/a_test_1.html")}),
       base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "a.test",
                                        "/a_test_2.html")})});

  // Tab 1: navigate to site a and open its consent dialog, but don't accept
  // it yet.
  content::WebContents* dialog_wc_a = nullptr;
  ASSERT_NO_FATAL_FAILURE(NavigateAndClickOnPsstLocationBarIcon(
      url_a, ui::EF_LEFT_MOUSE_BUTTON, &dialog_wc_a));
  ASSERT_TRUE(dialog_wc_a);
  content::WebContents* const tab_a_contents = web_contents();

  // Tab 2: while tab 1's dialog is still open and unaccepted, open a second
  // tab on a different PSST-supported site and open its consent dialog too.
  content::WebContents& tab_b_contents_ref =
      chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  content::WebContents* const tab_b_contents = &tab_b_contents_ref;
  ASSERT_EQ(2, browser()->tab_strip_model()->count());

  // Only uid "1" is accepted for site b below, so task "2" is filtered out
  // entirely and b_test_2.html is never visited (see
  // StartScriptHandlerBothScriptsExecuted_SkipOneTarget for the same
  // behavior on site a).
  PsstWebContentsConsoleObserver console_observer_b(
      tab_b_contents,
      {base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "b.test",
                                        "/b_test_0.html")}),
       base::StrCat({kUserScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "b.test",
                                        "/b_test_1.html")})},
      {base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "b.test",
                                        "/b_test_0.html")}),
       base::StrCat({kPolicyScriptLogPrefix,
                     CreateTestUtf16URL(https_server_, "b.test",
                                        "/b_test_1.html")})});

  content::WebContents* dialog_wc_b = nullptr;
  ASSERT_NO_FATAL_FAILURE(NavigateAndClickOnPsstLocationBarIcon(
      url_b, ui::EF_LEFT_MOUSE_BUTTON, &dialog_wc_b));
  ASSERT_TRUE(dialog_wc_b);

  // Switch the active tab back and forth between the two tabs while both
  // dialogs remain open, then accept each dialog while the *other* tab is
  // active. If a dialog's handler followed the active tab instead of its own
  // initiator tab, this would apply the wrong site's consent to the wrong tab.
  browser()->tab_strip_model()->ActivateTabAt(1);
  ASSERT_EQ(tab_b_contents, web_contents());

  const std::vector<std::string> perform_uids_a = {"1", "2"};
  ASSERT_TRUE(AcceptModalDialog(
      dialog_wc_a, url::Origin::Create(url_a).GetURL().spec(),
      perform_uids_a));

  browser()->tab_strip_model()->ActivateTabAt(0);
  ASSERT_EQ(tab_a_contents, web_contents());

  const std::vector<std::string> perform_uids_b = {"1"};
  ASSERT_TRUE(AcceptModalDialog(
      dialog_wc_b, url::Origin::Create(url_b).GetURL().spec(),
      perform_uids_b));

  // Both flows should run to completion in parallel without interfering with
  // each other.
  ASSERT_TRUE(console_observer_a.Wait());
  EXPECT_TRUE(console_observer_a.CheckMessages());
  ASSERT_TRUE(console_observer_b.Wait());
  EXPECT_TRUE(console_observer_b.CheckMessages());

  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return tab_a_contents->GetLastCommittedURL() == url_a; }));
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return tab_b_contents->GetLastCommittedURL() == url_b; }));

  // Each site's PSST settings must reflect what was accepted for that site,
  // not the other tab's choice.
  auto psst_settings_a = GetPsstSettingsService()->GetPsstWebsiteSettings(
      url::Origin::Create(url_a), kASiteSignedInUserId);
  ASSERT_TRUE(psst_settings_a);
  EXPECT_EQ(psst_settings_a->consent_status, ConsentStatus::kAllow);
  EXPECT_EQ(psst_settings_a->user_id, kASiteSignedInUserId);
  EXPECT_EQ(psst_settings_a->uids_to_perform, perform_uids_a);

  auto psst_settings_b = GetPsstSettingsService()->GetPsstWebsiteSettings(
      url::Origin::Create(url_b), kBSiteSignedInUserId);
  ASSERT_TRUE(psst_settings_b);
  EXPECT_EQ(psst_settings_b->consent_status, ConsentStatus::kAllow);
  EXPECT_EQ(psst_settings_b->user_id, kBSiteSignedInUserId);
  EXPECT_EQ(psst_settings_b->uids_to_perform, perform_uids_b);

  ASSERT_TRUE(CloseModalDialog(dialog_wc_a));
  ASSERT_TRUE(CloseModalDialog(dialog_wc_b));
}

}  // namespace psst

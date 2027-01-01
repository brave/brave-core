// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ai_chat/content/browser/workspace_associated_content.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "base/base_paths.h"
#include "base/containers/flat_set.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/scoped_path_override.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "brave/browser/ai_chat/ai_chat_service_factory.h"
#include "brave/browser/ai_chat/workspace_associated_content_browsertest_base.h"
#include "brave/components/ai_chat/core/browser/ai_chat_service.h"
#include "brave/components/ai_chat/core/browser/associated_content_delegate.h"
#include "brave/components/ai_chat/core/browser/associated_content_manager.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/constants/webui_url_constants.h"
#include "build/build_config.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/file_system_access/chrome_file_system_access_permission_context.h"
#include "chrome/browser/file_system_access/file_system_access_permission_context_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/test_utils.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "pdf/buildflags.h"
#include "printing/buildflags/buildflags.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace ai_chat {

namespace {

// Evaluates to whether the workspace page has a directory handle saved in
// IndexedDB.
constexpr char kHasStoredHandleJs[] = R"JS(
    new Promise((resolve, reject) => {
      const open = indexedDB.open('leo-workspace', 1);
      open.onerror = () => reject(open.error);
      open.onupgradeneeded = () => open.result.createObjectStore('handles');
      open.onsuccess = () => {
        const db = open.result;
        const request =
            db.transaction('handles').objectStore('handles').get('root');
        request.onerror = () => reject(request.error);
        request.onsuccess = () => {
          db.close();
          resolve(!!request.result);
        };
      };
    })
)JS";

// Writes a file to the page's origin private file system, as a workspace with
// no folder does when its tools write to it.
constexpr char kWriteOpfsFileJs[] = R"JS(
    (async () => {
      const root = await navigator.storage.getDirectory();
      const file = await root.getFileHandle('note.txt', {create: true});
      const writable = await file.createWritable();
      await writable.write('note');
      await writable.close();
    })()
)JS";

// Evaluates to whether the file kWriteOpfsFileJs writes exists.
constexpr char kHasOpfsFileJs[] = R"JS(
    navigator.storage.getDirectory()
        .then(root => root.getFileHandle('note.txt'))
        .then(() => true, () => false)
)JS";

}  // namespace
// Covers the browser-side half of the workspace pipeline: the hidden
// chrome-untrusted://<uuid>.leo-workspace page is created and loaded, the
// workspace origin is granted File System Access, the workspace frames its own
// viewer at chrome-untrusted://view.<uuid>.leo-workspace and nothing else, and
// the delegate reports itself as a tool host. The page's own tool registration
// (WebMCP) is covered separately by the workspace tools browser test, which
// needs the workspace bundle.
class WorkspaceAssociatedContentBrowserTest
    : public WorkspaceAssociatedContentBrowserTestBase {
 public:
  explicit WorkspaceAssociatedContentBrowserTest(bool enable_web_mcp = false)
      : WorkspaceAssociatedContentBrowserTestBase(enable_web_mcp) {}
  ~WorkspaceAssociatedContentBrowserTest() override = default;

 protected:
  // Where a PRE_ test leaves what the test after the restart needs.
  base::FilePath GetRestoreStatePath(std::string_view name) {
    return browser()->GetProfile()->GetPath().AppendASCII(name);
  }

  // The setting with which File System Access keeps an origin's grants.
  ContentSetting GetFolderAccessSetting(const GURL& url) {
    return HostContentSettingsMapFactory::GetForProfile(browser()->GetProfile())
        ->GetContentSetting(
            url, url,
            ContentSettingsType::FILE_SYSTEM_ACCESS_EXTENDED_PERMISSION);
  }

  bool HasStoredGrants(const GURL& url) {
    return !HostContentSettingsMapFactory::GetForProfile(
                browser()->GetProfile())
                ->GetWebsiteSetting(
                    url, GURL(),
                    ContentSettingsType::FILE_SYSTEM_ACCESS_CHOOSER_DATA)
                .is_none();
  }

  ChromeFileSystemAccessPermissionContext* permission_context() {
    return FileSystemAccessPermissionContextFactory::GetForProfile(
        browser()->GetProfile());
  }

  // Navigates the active tab to `url`, returning whether a document at that URL
  // actually loaded. `ui_test_utils::NavigateToURL()` can't be used for this,
  // as it reports success for committed error pages too.
  [[nodiscard]] bool NavigateActiveTabAndGetSuccess(
      const GURL& url,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(
        base::StrCat({location.ToString(), " navigating to ", url.spec()}));
    content::WebContents* web_contents =
        browser()->tab_strip_model()->GetActiveWebContents();
    content::TestNavigationObserver observer(web_contents);
    EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    observer.Wait();
    return observer.last_navigation_succeeded();
  }

  // Gives |content| to a new conversation, which is persisted with it as it
  // is when its first entry is added, so the workspace is referenced after a
  // restart.
  void PersistConversationWithWorkspace(
      std::unique_ptr<WorkspaceAssociatedContent> content) {
    auto* service =
        AIChatServiceFactory::GetForBrowserContext(browser()->GetProfile());
    ConversationHandler* conversation = service->CreateConversation();
    const GURL workspace_url = content->url();
    service->AssociateOwnedContent(std::move(content),
                                   conversation->get_conversation_uuid());

    auto entry = mojom::ConversationTurn::New();
    entry->uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
    entry->character_type = mojom::CharacterType::HUMAN;
    entry->action_type = mojom::ActionType::QUERY;
    entry->text = "question";
    entry->created_time = base::Time::Now();
    // As the conversation does with content not yet sent.
    conversation->associated_content_manager()->AssociateUnsentContentWithTurn(
        entry);
    const PageContent page_content("", mojom::ContentType::Workspace);
    service->OnConversationEntryAdded(conversation, entry,
                                      PageContents{std::cref(page_content)});

    // Read after the write, so it has landed by the time this replies.
    base::test::TestFuture<std::optional<base::flat_set<GURL>>> referenced;
    service->GetReferencedWorkspaceUrls(referenced.GetCallback());
    ASSERT_TRUE(referenced.Get().has_value());
    EXPECT_TRUE(referenced.Get()->contains(workspace_url));
  }

  [[nodiscard]] static bool Reload(content::WebContents* web_contents) {
    web_contents->GetController().Reload(content::ReloadType::NORMAL,
                                         /*check_for_repost=*/false);
    return content::WaitForLoadStop(web_contents);
  }

  // The read/write permission |web_contents|'s page has for the folder handle
  // it stored. Runs without a user gesture, with which the page could prompt.
  static std::string GetFolderPermission(content::WebContents* web_contents) {
    return content::EvalJs(web_contents, base::StrCat({kGetStoredHandleJs, R"JS(
          .then(handle => handle.queryPermission({mode: 'readwrite'}))
      )JS"}),
                           content::EXECUTE_SCRIPT_NO_USER_GESTURE)
        .ExtractString();
  }

  base::flat_set<GURL> GetStoredWorkspaceUrls() {
    base::test::TestFuture<base::flat_set<GURL>> stored;
    WorkspaceDataDeleterDelegate(*browser()->GetProfile())
        .GetStoredWorkspaceUrls(stored.GetCallback());
    return stored.Take();
  }
};

IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       LoadsHiddenWorkspacePageForPickedFolder) {
  const base::FilePath folder = CreateWorkspaceFolder();
  auto* content = CreateContent(folder);

  // The content is identified by workspace://<uuid>, which is what's stored
  // with the conversation and never loaded.
  EXPECT_TRUE(content->url().SchemeIs(kAIChatWorkspaceScheme));
  const std::string workspace_uuid(content->url().host());
  EXPECT_TRUE(base::Uuid::ParseLowercase(workspace_uuid).is_valid());

  // The content's own uuid is independent of the workspace's, as several
  // conversations can attach the same workspace.
  EXPECT_TRUE(base::Uuid::ParseLowercase(content->uuid()).is_valid());
  EXPECT_NE(workspace_uuid, content->uuid());

  // Each workspace's page is served from its own
  // chrome-untrusted://<uuid>.leo-workspace subdomain, so no two conversations
  // share an origin (and therefore neither storage nor File System Access
  // grants).
  const GURL url = content->page_url();
  EXPECT_TRUE(url.SchemeIs(content::kChromeUIUntrustedScheme));
  EXPECT_EQ(workspace_uuid + "." + kAIChatLeoWorkspaceUIHost, url.host());
  EXPECT_EQ("/", url.path());
  // Tools, and so tool permissions, belong to the page's origin, not the
  // (opaque) origin of the workspace:// URL.
  EXPECT_EQ(url::Origin::Create(url), content->GetOrigin());
  EXPECT_FALSE(content->GetOrigin().opaque());

  // The page is a headless tool host: it must never be visible to the user.
  content::WebContents* web_contents = content->GetWebContentsForTesting();
  ASSERT_TRUE(web_contents);
  EXPECT_EQ(content::Visibility::HIDDEN, web_contents->GetVisibility());

  ASSERT_TRUE(content::WaitForLoadStop(web_contents));
  // The page is loaded without the folder, so it is never told which folder it
  // has and cannot ask for a different one.
  EXPECT_EQ(url, web_contents->GetLastCommittedURL());
  EXPECT_FALSE(web_contents->GetLastCommittedURL().has_query());

  // Once loaded, the delegate is a live tool host, so the next generation loop
  // harvests whatever the page registered.
  EXPECT_TRUE(base::test::RunUntil([&] { return content->tools_attached(); }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       GrantsFileSystemAccessToWorkspaceOriginOnLoad) {
  const base::FilePath folder = CreateWorkspaceFolder();
  auto* content = CreateContent(folder);
  const GURL workspace_url = content->page_url();
  ASSERT_EQ(CONTENT_SETTING_ASK, GetFolderAccessSetting(workspace_url));

  ASSERT_TRUE(content::WaitForLoadStop(content->GetWebContentsForTesting()));
  ASSERT_TRUE(base::test::RunUntil([&] { return content->tools_attached(); }));

  // The handle is delivered without a permission prompt, which requires the
  // workspace origin to hold read/write File System Access grants.
  EXPECT_EQ(CONTENT_SETTING_ALLOW, GetFolderAccessSetting(workspace_url));

  // The handle the page received is for the folder this content was created
  // with.
#if BUILDFLAG(IS_WIN)
  // %TEMP% is under %LOCALAPPDATA%, which the File System Access blocklist
  // blocks child access to, so check the folder's unique name instead.
  EXPECT_EQ(folder.BaseName().AsUTF8Unsafe(),
            content::EvalJs(content->GetWebContentsForTesting(),
                            base::StrCat({kGetStoredHandleJs,
                                          ".then(handle => handle.name)"})));
#else
  // Read the test file through the handle the page saved to IndexedDB.
  EXPECT_EQ("hello world",
            content::EvalJs(content->GetWebContentsForTesting(),
                            base::StrCat({kGetStoredHandleJs, R"JS(
          .then(handle => handle.getFileHandle('hello.txt'))
          .then(file => file.getFile())
          .then(file => file.text())
      )JS"})));
#endif

  // The grant is scoped to this workspace's own origin: it must not extend to
  // the workspace host itself, nor to any other workspace's subdomain.
  for (const GURL& other_url :
       {GURL(base::StrCat({content::kChromeUIUntrustedScheme,
                           url::kStandardSchemeSeparator,
                           kAIChatLeoWorkspaceUIHost, "/"})),
        GURL(base::StrCat({content::kChromeUIUntrustedScheme,
                           url::kStandardSchemeSeparator, "other",
                           kAIChatLeoWorkspaceUIHostSuffix, "/"}))}) {
    EXPECT_EQ(CONTENT_SETTING_ASK, GetFolderAccessSetting(other_url))
        << other_url;
  }
}

// Two workspaces must end up as two entirely separate origins, in separate
// renderer processes, which is the point of the per-workspace subdomain.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       WorkspacesAreIsolatedFromEachOther) {
  auto* first = CreateContent(CreateWorkspaceFolder());
  auto* second = CreateContent(CreateWorkspaceFolder());

  content::WebContents* first_contents = first->GetWebContentsForTesting();
  content::WebContents* second_contents = second->GetWebContentsForTesting();
  ASSERT_TRUE(content::WaitForLoadStop(first_contents));
  ASSERT_TRUE(content::WaitForLoadStop(second_contents));

  const url::Origin first_origin =
      first_contents->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  const url::Origin second_origin =
      second_contents->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  ASSERT_FALSE(first_origin.opaque());
  ASSERT_FALSE(second_origin.opaque());
  EXPECT_EQ(url::Origin::Create(first->page_url()), first_origin);
  EXPECT_EQ(url::Origin::Create(second->page_url()), second_origin);
  EXPECT_EQ(first->GetOrigin(), first_origin);
  EXPECT_EQ(second->GetOrigin(), second_origin);
  EXPECT_NE(first_origin, second_origin);

  // Distinct sites, so distinct processes.
  EXPECT_NE(first_contents->GetPrimaryMainFrame()->GetProcess(),
            second_contents->GetPrimaryMainFrame()->GetProcess());

  // Each subdomain is served its own bundle, rather than falling back to a data
  // source registered for the workspace host.
  EXPECT_TRUE(first_contents->GetWebUI());
  EXPECT_TRUE(second_contents->GetWebUI());
}

IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       ContributesNoPageTextToTheConversation) {
  auto* content = CreateContent(CreateWorkspaceFolder());
  ASSERT_TRUE(content::WaitForLoadStop(content->GetWebContentsForTesting()));

  // The value of this content is its tools, not its text: sending the
  // workspace page's markup to the model would be noise.
  base::test::TestFuture<PageContent> page_content;
  content->GetContent(page_content.GetCallback());
  EXPECT_EQ(PageContent("", mojom::ContentType::Workspace), page_content.Get());
  EXPECT_TRUE(page_content.Get().content.empty());
}

IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       ReportsNoToolsBeforeThePageIsReady) {
  auto* content = CreateContent(CreateWorkspaceFolder());

  // Before the page loads, GetContentTools must reply synchronously and empty:
  // a late reply for the initial (about:blank) document would clobber the
  // attach done on load.
  base::test::TestFuture<std::vector<std::unique_ptr<Tool>>> tools;
  content->GetContentTools(tools.GetCallback());
  ASSERT_TRUE(tools.IsReady());
  EXPECT_TRUE(tools.Take().empty());
  EXPECT_FALSE(content->tools_attached());
}

IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       DestroyingContentBeforeLoadDoesNotCrash) {
  // Owned here rather than by the fixture, so it can be destroyed before its
  // page loads (and so before the page writes to IndexedDB).
  auto content = std::make_unique<WorkspaceAssociatedContent>(
      CreateWorkspaceFolder(), browser()->GetProfile(), base::DoNothing());
  // The navigation started in the constructor is still in flight.
  content.reset();
}

// CreateFromUrl restores a workspace from the workspace://<uuid> URL stored
// with the conversation, loading its chrome-untrusted page.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       CreateFromUrlRestoresWorkspace) {
  const std::string uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
  const GURL url(base::StrCat(
      {kAIChatWorkspaceScheme, url::kStandardSchemeSeparator, uuid}));
  auto content = WorkspaceAssociatedContent::CreateFromUrl(
      url, /*content_uuid=*/uuid, browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(content);
  EXPECT_EQ(uuid, content->uuid());
  EXPECT_EQ(url, content->url());

  const GURL page_url(base::StrCat({content::kChromeUIUntrustedScheme,
                                    url::kStandardSchemeSeparator, uuid,
                                    kAIChatLeoWorkspaceUIHostSuffix, "/"}));
  EXPECT_EQ(page_url, content->page_url());
  EXPECT_EQ(url::Origin::Create(page_url), content->GetOrigin());

  content::WebContents* web_contents = content->GetWebContentsForTesting();
  ASSERT_TRUE(content::WaitForLoadStop(web_contents));
  EXPECT_EQ(page_url, web_contents->GetLastCommittedURL());
  EXPECT_TRUE(base::test::RunUntil([&] { return content->tools_attached(); }));
}

// Deleting a workspace removes what its origin stored, so that restoring it
// finds neither the folder handle nor the grants to use it.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       DeleteWorkspaceDataClearsStorageAndGrants) {
  auto* content = CreateContent(CreateWorkspaceFolder());
  const GURL workspace_url = content->url();
  const GURL page_url = content->page_url();
  ASSERT_TRUE(WaitForStoredHandle(content));
  ASSERT_EQ(CONTENT_SETTING_ALLOW, GetFolderAccessSetting(page_url));
  ASSERT_TRUE(HasStoredGrants(page_url));
  DestroyContents();

  // A second workspace must be left alone.
  auto* other = CreateContent(CreateWorkspaceFolder());
  ASSERT_TRUE(WaitForStoredHandle(other));

  base::test::TestFuture<void> deleted;
  WorkspaceDataDeleterDelegate(*browser()->GetProfile())
      .DeleteWorkspaceData(workspace_url, deleted.GetCallback());
  ASSERT_TRUE(deleted.Wait());

  EXPECT_EQ(CONTENT_SETTING_ASK, GetFolderAccessSetting(page_url));
  EXPECT_FALSE(HasStoredGrants(page_url));
  EXPECT_EQ(CONTENT_SETTING_ALLOW, GetFolderAccessSetting(other->page_url()));
  EXPECT_TRUE(HasStoredGrants(other->page_url()));

  // The restored page finds no saved handle.
  auto restored = WorkspaceAssociatedContent::CreateFromUrl(
      workspace_url, std::nullopt, browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(restored);
  content::WebContents* web_contents = restored->GetWebContentsForTesting();
  ASSERT_TRUE(content::WaitForLoadStop(web_contents));
  EXPECT_EQ(false, content::EvalJs(web_contents, kHasStoredHandleJs));
}

// Deleting the conversation that attached a workspace deletes the workspace's
// data through the remover AIChatServiceFactory wires to AIChatService, so the
// wiring between the two halves holds.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       DeleteLastConversationDeletesWorkspaceData) {
  auto* service =
      AIChatServiceFactory::GetForBrowserContext(browser()->GetProfile());
  ConversationHandler* conversation = service->CreateConversation();
  const std::string conversation_uuid = conversation->get_conversation_uuid();

  // The conversation owns the workspace, as it does in production, so the
  // workspace's page is destroyed along with the conversation. (The fixture
  // can't own it: its teardown waits for a stored handle the deletion clears.)
  auto content = std::make_unique<WorkspaceAssociatedContent>(
      CreateWorkspaceFolder(), browser()->GetProfile(), base::DoNothing());
  const GURL page_url = content->page_url();
  ASSERT_TRUE(WaitForStoredHandle(content.get()));
  ASSERT_EQ(CONTENT_SETTING_ALLOW, GetFolderAccessSetting(page_url));
  service->AssociateOwnedContent(std::move(content), conversation_uuid);

  service->DeleteConversation(conversation_uuid);

  // Deleting the conversation and clearing the workspace's data are both
  // asynchronous.
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return GetFolderAccessSetting(page_url) == CONTENT_SETTING_ASK; }));
}

// The folder a PRE_ test leaves for the restart has to be under the system temp
// directory, which on Windows is inside one File System Access blocks, and it
// checks that blocklist when it reads a stored handle back.
class WorkspaceAssociatedContentRestoreBrowserTest
    : public WorkspaceAssociatedContentBrowserTest {
 public:
  WorkspaceAssociatedContentRestoreBrowserTest() {
    deserialize_blocklist_feature_list_.InitFromCommandLine(
        /*enable_features=*/"",
        /*disable_features=*/"FileSystemAccessDeserializeBlocklistCheck");
  }

 private:
  base::test::ScopedFeatureList deserialize_blocklist_feature_list_;
};

IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       PRE_RestoredWorkspaceKeepsFolderAccess) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  // The folder must outlive this test, so it can't be in |temp_dir_|, and File
  // System Access blocks the profile directory.
  base::FilePath folder;
  ASSERT_TRUE(
      base::CreateNewTempDirectory(FILE_PATH_LITERAL("workspace"), &folder));
  auto content = std::make_unique<WorkspaceAssociatedContent>(
      folder, browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(WaitForStoredHandle(content.get()));
  ASSERT_TRUE(base::WriteFile(GetRestoreStatePath("workspace_url"),
                              content->url().spec()));
  ASSERT_TRUE(base::WriteFile(GetRestoreStatePath("workspace_folder"),
                              folder.AsUTF8Unsafe()));
  // Otherwise the workspace's data is deleted at startup.
  PersistConversationWithWorkspace(std::move(content));
}

// After a restart, the restored page reopens its folder from the handle it
// saved, with the access it was granted when the workspace was created.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       RestoredWorkspaceKeepsFolderAccess) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  std::string workspace_url;
  std::string folder;
  ASSERT_TRUE(base::ReadFileToString(GetRestoreStatePath("workspace_url"),
                                     &workspace_url));
  ASSERT_TRUE(
      base::ReadFileToString(GetRestoreStatePath("workspace_folder"), &folder));

  auto content = WorkspaceAssociatedContent::CreateFromUrl(
      GURL(workspace_url), /*content_uuid=*/std::nullopt,
      browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(content);
  ASSERT_TRUE(content::WaitForLoadStop(content->GetWebContentsForTesting()));
  EXPECT_EQ("granted", content::EvalJs(content->GetWebContentsForTesting(),
                                       base::StrCat({kGetStoredHandleJs, R"JS(
          .then(handle => handle.queryPermission({mode: 'readwrite'}))
      )JS"})));

  // The toolbar offers Remove access only for active access.
  EXPECT_TRUE(permission_context()->OriginHasReadAccess(content->GetOrigin()));
  EXPECT_TRUE(permission_context()->OriginHasWriteAccess(content->GetOrigin()));

  permission_context()->RevokeGrants(content->GetOrigin());
  ASSERT_TRUE(Reload(content->GetWebContentsForTesting()));
  EXPECT_EQ("prompt", GetFolderPermission(content->GetWebContentsForTesting()));
  EXPECT_FALSE(
      permission_context()->OriginHasWriteAccess(content->GetOrigin()));

  EXPECT_TRUE(
      base::DeletePathRecursively(base::FilePath::FromUTF8Unsafe(folder)));
}

// Neither a page that is already open nor a reloaded one gets back the access
// the user removed with the toolbar's Remove access button.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       RemovedFolderAccessIsNotRestoredByThePage) {
  const base::FilePath folder = CreateWorkspaceFolder();
  auto* content = CreateContent(folder);
  ASSERT_TRUE(WaitForStoredHandle(content));

  // The page is also open in a tab, as when the user opens a file from it.
  ASSERT_TRUE(NavigateActiveTabAndGetSuccess(content->page_url()));
  content::WebContents* tab =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_EQ("granted", GetFolderPermission(tab));

  permission_context()->RevokeGrants(content->GetOrigin());
  EXPECT_EQ("prompt", GetFolderPermission(tab));

  for (content::WebContents* web_contents :
       {tab, content->GetWebContentsForTesting()}) {
    ASSERT_TRUE(Reload(web_contents));
    EXPECT_EQ("prompt", GetFolderPermission(web_contents));
  }

  // The workspace's data must still be found, to be deleted with its
  // conversation.
  EXPECT_TRUE(GetStoredWorkspaceUrls().contains(content->url()));

  // Attaching the folder again restores access to it.
  auto* reattached = CreateContent(folder);
  ASSERT_TRUE(WaitForStoredHandle(reattached));
  EXPECT_EQ("granted",
            GetFolderPermission(reattached->GetWebContentsForTesting()));
}

// Site settings can also remove a single folder.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       FolderRemovedInSiteSettingsIsNotRestoredByThePage) {
  const base::FilePath folder = CreateWorkspaceFolder();
  auto* content = CreateContent(folder);
  ASSERT_TRUE(WaitForStoredHandle(content));
  content::WebContents* web_contents = content->GetWebContentsForTesting();
  ASSERT_EQ("granted", GetFolderPermission(web_contents));

  permission_context()->RevokeGrant(content->GetOrigin(), folder);
  EXPECT_EQ("prompt", GetFolderPermission(web_contents));

  ASSERT_TRUE(Reload(web_contents));
  EXPECT_EQ("prompt", GetFolderPermission(web_contents));
}

// Unchecking "Allow on every visit" keeps the access for this session, so the
// toolbar must still offer to remove it.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       SessionFolderAccessCanBeRemovedAfterReload) {
  auto* content = CreateContent(CreateWorkspaceFolder());
  ASSERT_TRUE(WaitForStoredHandle(content));
  content::WebContents* web_contents = content->GetWebContentsForTesting();

  permission_context()->RemoveOriginExtendedPermissionByUser(
      content->GetOrigin());
  ASSERT_TRUE(Reload(web_contents));
  EXPECT_EQ("granted", GetFolderPermission(web_contents));
  EXPECT_TRUE(permission_context()->OriginHasWriteAccess(content->GetOrigin()));
}

IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       BlockingFileAccessAppliesAfterReload) {
  for (auto guard : {ContentSettingsType::FILE_SYSTEM_READ_GUARD,
                     ContentSettingsType::FILE_SYSTEM_WRITE_GUARD}) {
    SCOPED_TRACE(static_cast<int>(guard));
    auto* content = CreateContent(CreateWorkspaceFolder());
    ASSERT_TRUE(WaitForStoredHandle(content));
    content::WebContents* web_contents = content->GetWebContentsForTesting();
    ASSERT_EQ("granted", GetFolderPermission(web_contents));

    auto* settings =
        HostContentSettingsMapFactory::GetForProfile(browser()->GetProfile());
    settings->SetDefaultContentSetting(guard, CONTENT_SETTING_BLOCK);
    // The old document keeps its access until it's gone.
    content::RenderFrameDeletedObserver old_document(
        web_contents->GetPrimaryMainFrame());
    ASSERT_TRUE(Reload(web_contents));
    old_document.WaitUntilDeleted();
    EXPECT_NE("granted", GetFolderPermission(web_contents));
    settings->SetDefaultContentSetting(guard, CONTENT_SETTING_DEFAULT);
  }
}

IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       PRE_RemovedFolderAccessStaysRemovedAfterRestart) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::FilePath folder;
  ASSERT_TRUE(
      base::CreateNewTempDirectory(FILE_PATH_LITERAL("workspace"), &folder));
  auto content = std::make_unique<WorkspaceAssociatedContent>(
      folder, browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(WaitForStoredHandle(content.get()));
  ASSERT_TRUE(base::WriteFile(GetRestoreStatePath("workspace_url"),
                              content->url().spec()));
  ASSERT_TRUE(base::WriteFile(GetRestoreStatePath("workspace_folder"),
                              folder.AsUTF8Unsafe()));

  permission_context()->RevokeGrants(content->GetOrigin());
  PersistConversationWithWorkspace(std::move(content));
}

IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       RemovedFolderAccessStaysRemovedAfterRestart) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  std::string workspace_url;
  std::string folder;
  ASSERT_TRUE(base::ReadFileToString(GetRestoreStatePath("workspace_url"),
                                     &workspace_url));
  ASSERT_TRUE(
      base::ReadFileToString(GetRestoreStatePath("workspace_folder"), &folder));

  auto content = WorkspaceAssociatedContent::CreateFromUrl(
      GURL(workspace_url), /*content_uuid=*/std::nullopt,
      browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(content);
  ASSERT_TRUE(content::WaitForLoadStop(content->GetWebContentsForTesting()));
  EXPECT_EQ("prompt", GetFolderPermission(content->GetWebContentsForTesting()));

  EXPECT_TRUE(
      base::DeletePathRecursively(base::FilePath::FromUTF8Unsafe(folder)));
}

// Leaves data behind for workspaces nothing references, as is left by
// conversations that can't be persisted, e.g. temporary ones, which were still
// loaded at shutdown, and for one a persisted conversation references.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       PRE_StartupDeletesUnreferencedWorkspaceData) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  // Has its folder's handle in IndexedDB, and File System Access grants.
  auto* folder_workspace = CreateContent(CreateWorkspaceFolder());
  ASSERT_TRUE(WaitForStoredHandle(folder_workspace));
  ASSERT_EQ(CONTENT_SETTING_ALLOW,
            GetFolderAccessSetting(folder_workspace->page_url()));

  // Has no folder, so only what it writes to its origin private file system,
  // and no site settings.
  auto opfs_workspace = std::make_unique<WorkspaceAssociatedContent>(
      std::nullopt, browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(
      content::WaitForLoadStop(opfs_workspace->GetWebContentsForTesting()));
  ASSERT_TRUE(content::ExecJs(opfs_workspace->GetWebContentsForTesting(),
                              kWriteOpfsFileJs));

  // Has only a grant, and no storage, as its page never loaded.
  const GURL grant_only_page_url(base::StrCat(
      {content::kChromeUIUntrustedScheme, url::kStandardSchemeSeparator,
       base::Uuid::GenerateRandomV4().AsLowercaseString(),
       kAIChatLeoWorkspaceUIHostSuffix, "/"}));
  HostContentSettingsMapFactory::GetForProfile(browser()->GetProfile())
      ->SetContentSettingDefaultScope(
          grant_only_page_url, grant_only_page_url,
          ContentSettingsType::FILE_SYSTEM_ACCESS_EXTENDED_PERMISSION,
          CONTENT_SETTING_ALLOW);

  // The folder must outlive this test for the handle to be read back.
  base::FilePath folder;
  ASSERT_TRUE(
      base::CreateNewTempDirectory(FILE_PATH_LITERAL("workspace"), &folder));
  auto referenced_workspace = std::make_unique<WorkspaceAssociatedContent>(
      folder, browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(WaitForStoredHandle(referenced_workspace.get()));

  ASSERT_TRUE(base::WriteFile(GetRestoreStatePath("folder_workspace_url"),
                              folder_workspace->url().spec()));
  ASSERT_TRUE(base::WriteFile(GetRestoreStatePath("opfs_workspace_url"),
                              opfs_workspace->url().spec()));
  ASSERT_TRUE(base::WriteFile(GetRestoreStatePath("grant_only_page_url"),
                              grant_only_page_url.spec()));
  ASSERT_TRUE(base::WriteFile(GetRestoreStatePath("referenced_workspace_url"),
                              referenced_workspace->url().spec()));
  ASSERT_TRUE(base::WriteFile(GetRestoreStatePath("workspace_folder"),
                              folder.AsUTF8Unsafe()));
  PersistConversationWithWorkspace(std::move(referenced_workspace));
}

// At startup, the data of the workspaces nothing references is deleted, as it
// can't be relied on to be deleted while the profile shuts down, and that of
// the referenced one is kept.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentRestoreBrowserTest,
                       StartupDeletesUnreferencedWorkspaceData) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  auto read_url = [&](std::string_view name) {
    std::string url;
    EXPECT_TRUE(base::ReadFileToString(GetRestoreStatePath(name), &url));
    return GURL(url);
  };
  const GURL folder_workspace_url = read_url("folder_workspace_url");
  const GURL opfs_workspace_url = read_url("opfs_workspace_url");
  const GURL grant_only_page_url = read_url("grant_only_page_url");
  const GURL referenced_workspace_url = read_url("referenced_workspace_url");
  std::string folder;
  ASSERT_TRUE(
      base::ReadFileToString(GetRestoreStatePath("workspace_folder"), &folder));

  // The deletion has been started (see SetUpOnMainThread()), but clearing
  // storage is asynchronous.
  ASSERT_TRUE(base::test::RunUntil([&] {
    base::flat_set<GURL> stored = GetStoredWorkspaceUrls();
    return !stored.contains(folder_workspace_url) &&
           !stored.contains(opfs_workspace_url);
  }));
  EXPECT_TRUE(GetStoredWorkspaceUrls().contains(referenced_workspace_url));
  EXPECT_EQ(CONTENT_SETTING_ASK, GetFolderAccessSetting(grant_only_page_url));

  // Checked through the pages too, as what's found to have been stored is what
  // decides what's deleted.
  auto restore = [&](const GURL& url) {
    auto content = WorkspaceAssociatedContent::CreateFromUrl(
        url, /*content_uuid=*/std::nullopt, browser()->GetProfile(),
        base::DoNothing());
    EXPECT_TRUE(content);
    EXPECT_TRUE(content::WaitForLoadStop(content->GetWebContentsForTesting()));
    return content;
  };
  auto folder_workspace = restore(folder_workspace_url);
  EXPECT_EQ(CONTENT_SETTING_ASK,
            GetFolderAccessSetting(folder_workspace->page_url()));
  EXPECT_EQ(false, content::EvalJs(folder_workspace->GetWebContentsForTesting(),
                                   kHasStoredHandleJs));

  auto opfs_workspace = restore(opfs_workspace_url);
  EXPECT_EQ(false, content::EvalJs(opfs_workspace->GetWebContentsForTesting(),
                                   kHasOpfsFileJs));

  auto referenced_workspace = restore(referenced_workspace_url);
  EXPECT_EQ(CONTENT_SETTING_ALLOW,
            GetFolderAccessSetting(referenced_workspace->page_url()));
  EXPECT_EQ(true,
            content::EvalJs(referenced_workspace->GetWebContentsForTesting(),
                            kHasStoredHandleJs));

  EXPECT_TRUE(
      base::DeletePathRecursively(base::FilePath::FromUTF8Unsafe(folder)));
}

// Stored URLs are read back from the database, so anything that isn't exactly
// workspace://<uuid> is rejected (returning nullptr, rather than crashing). The
// uuid becomes a subdomain of the page's origin, so it must be a real one.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       CreateFromUrlRejectsInvalidUrls) {
  const std::string uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
  const std::string workspace = base::StrCat(
      {kAIChatWorkspaceScheme, url::kStandardSchemeSeparator, uuid});
  for (const GURL& url : {
           GURL(),
           // The page's URL is not the workspace's.
           GURL(base::StrCat({content::kChromeUIUntrustedScheme,
                              url::kStandardSchemeSeparator, uuid,
                              kAIChatLeoWorkspaceUIHostSuffix, "/"})),
           GURL(base::StrCat(
               {url::kHttpsScheme, url::kStandardSchemeSeparator, uuid})),
           // Not a uuid.
           GURL(base::StrCat(
               {kAIChatWorkspaceScheme, url::kStandardSchemeSeparator})),
           GURL(base::StrCat(
               {kAIChatWorkspaceScheme, url::kStandardSchemeSeparator, "abc"})),
           GURL(base::StrCat({kAIChatWorkspaceScheme,
                              url::kStandardSchemeSeparator, "evil.", uuid})),
           GURL(base::StrCat({kAIChatWorkspaceScheme,
                              url::kStandardSchemeSeparator,
                              base::ToUpperASCII(uuid)})),
           // Anything beyond the uuid.
           GURL(base::StrCat({workspace, "/"})),
           GURL(base::StrCat({workspace, "/path"})),
           GURL(base::StrCat({workspace, "?folder=/tmp"})),
           GURL(base::StrCat({workspace, "#ref"})),
           GURL(base::StrCat({workspace, ":123"})),
       }) {
    EXPECT_FALSE(WorkspaceAssociatedContent::CreateFromUrl(
        url, /*content_uuid=*/std::nullopt, browser()->GetProfile(),
        base::DoNothing()))
        << url.possibly_invalid_spec();
  }
}

// A workspace file opens in the workspace's page, which shows the file named by
// its #file= fragment. The path is escaped so it can't add other parameters.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest, GetFileUrl) {
  const std::string uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
  const GURL workspace(base::StrCat(
      {kAIChatWorkspaceScheme, url::kStandardSchemeSeparator, uuid}));
  const std::string page = base::StrCat({content::kChromeUIUntrustedScheme,
                                         url::kStandardSchemeSeparator, uuid,
                                         kAIChatLeoWorkspaceUIHostSuffix, "/"});

  EXPECT_EQ(WorkspaceAssociatedContent::GetFileUrl(workspace, "src/a b&c=d+e"),
            GURL(base::StrCat({page, "#file=src%2Fa%20b%26c%3Dd%2Be"})));

  EXPECT_FALSE(WorkspaceAssociatedContent::GetFileUrl(workspace, ""));
  EXPECT_FALSE(
      WorkspaceAssociatedContent::GetFileUrl(GURL(page), "src/app.tsx"));
  EXPECT_FALSE(WorkspaceAssociatedContent::GetFileUrl(
      GURL(base::StrCat({workspace.spec(), "/path"})), "src/app.tsx"));
}

// Each attachment of a workspace has its own content uuid.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       CreateFromUrlAttachesWithItsOwnContentUuid) {
  const std::string uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
  const GURL url(base::StrCat(
      {kAIChatWorkspaceScheme, url::kStandardSchemeSeparator, uuid}));
  const GURL page_url(base::StrCat({content::kChromeUIUntrustedScheme,
                                    url::kStandardSchemeSeparator, uuid,
                                    kAIChatLeoWorkspaceUIHostSuffix, "/"}));

  auto attached = WorkspaceAssociatedContent::CreateFromUrl(
      url, /*content_uuid=*/std::nullopt, browser()->GetProfile(),
      base::DoNothing());
  ASSERT_TRUE(attached);
  EXPECT_TRUE(base::Uuid::ParseLowercase(attached->uuid()).is_valid());
  EXPECT_NE(uuid, attached->uuid());
  EXPECT_EQ(url, attached->url());
  EXPECT_EQ(page_url, attached->page_url());

  const std::string content_uuid =
      base::Uuid::GenerateRandomV4().AsLowercaseString();
  auto restored = WorkspaceAssociatedContent::CreateFromUrl(
      url, content_uuid, browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(restored);
  EXPECT_EQ(content_uuid, restored->uuid());
  EXPECT_EQ(url, restored->url());
  EXPECT_EQ(page_url, restored->page_url());
}

// A workspace displays its contents in an iframe served from a further
// subdomain of its own host, so the viewer is a separate origin holding none of
// the workspace's File System Access grants and none of its storage.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       WorkspaceFramesItsOwnViewer) {
  auto* content = CreateContent(CreateWorkspaceFolder());
  content::WebContents* web_contents = content->GetWebContentsForTesting();
  ASSERT_TRUE(content::WaitForLoadStop(web_contents));

  const GURL viewer_url = ViewerURL(content->page_url());
  ASSERT_EQ(
      base::StrCat({kAIChatLeoWorkspaceViewUIHostPrefix, content->url().host(),
                    kAIChatLeoWorkspaceUIHostSuffix}),
      viewer_url.host());

  ASSERT_TRUE(FrameLoads(web_contents, viewer_url));

  content::RenderFrameHost* viewer =
      content::ChildFrameAt(web_contents->GetPrimaryMainFrame(), 0);
  ASSERT_TRUE(viewer);
  EXPECT_EQ(url::Origin::Create(viewer_url), viewer->GetLastCommittedOrigin());
  EXPECT_NE(web_contents->GetPrimaryMainFrame()->GetLastCommittedOrigin(),
            viewer->GetLastCommittedOrigin());

  // Grants are per-origin, and only the workspace is granted one.
  EXPECT_EQ(CONTENT_SETTING_ASK, GetFolderAccessSetting(viewer_url));
}

// Framing another workspace's viewer would let a workspace present unrelated
// contents as its own. The framer's frame-src rejects it first, so this only
// pins the outcome; the viewer's frame-ancestors is the redundant second half
// and no origin in this feature can reach it to exercise it on its own.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       WorkspaceCannotFrameAnotherWorkspacesViewer) {
  auto* first = CreateContent(CreateWorkspaceFolder());
  auto* second = CreateContent(CreateWorkspaceFolder());
  content::WebContents* first_contents = first->GetWebContentsForTesting();
  ASSERT_TRUE(content::WaitForLoadStop(first_contents));
  ASSERT_TRUE(content::WaitForLoadStop(second->GetWebContentsForTesting()));

  ASSERT_TRUE(FrameLoads(first_contents, ViewerURL(first->page_url())));
  EXPECT_FALSE(FrameLoads(first_contents, ViewerURL(second->page_url())));
  EXPECT_FALSE(first_contents->IsCrashed());
}

// `::workspace[path]{inline}` embeds a workspace file in the conversation, so
// the conversation frame (itself framed by the AI Chat page) must be able to
// frame the workspace page, which in turn frames its viewer.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       ConversationFrameCanFrameWorkspaceFile) {
  auto* content = CreateContent(CreateWorkspaceFolder());
  // Let the hidden page save its handle before another copy of it loads.
  ASSERT_TRUE(WaitForStoredHandle(content));

  // Appends an iframe for `url` to `parent` and returns it once it's loaded.
  auto add_frame = [](content::RenderFrameHost* parent,
                      const GURL& url) -> content::RenderFrameHost* {
    EXPECT_TRUE(content::ExecJs(parent, content::JsReplace(R"JS(
        new Promise(resolve => {
          const frame = document.createElement('iframe');
          frame.addEventListener('load', () => resolve());
          frame.src = $1;
          document.body.appendChild(frame);
        })
    )JS",
                                                           url)));
    return content::ChildFrameAt(parent, 0);
  };

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(NavigateActiveTabAndGetSuccess(GURL(kAIChatUIURL)));

  const GURL conversation_url(kAIChatUntrustedConversationUIURL);
  content::RenderFrameHost* conversation =
      add_frame(web_contents->GetPrimaryMainFrame(), conversation_url);
  ASSERT_TRUE(conversation);
  ASSERT_EQ(conversation_url, conversation->GetLastCommittedURL());
  ASSERT_FALSE(conversation->IsErrorDocument());

  const std::optional<GURL> file_url =
      WorkspaceAssociatedContent::GetFileUrl(content->url(), "hello.txt");
  ASSERT_TRUE(file_url);
  content::RenderFrameHost* workspace = add_frame(conversation, *file_url);
  ASSERT_TRUE(workspace);
  EXPECT_EQ(*file_url, workspace->GetLastCommittedURL());
  EXPECT_FALSE(workspace->IsErrorDocument());

  // The workspace page frames its viewer itself on seeing #file=.
  const GURL viewer_url = ViewerURL(content->page_url());
  content::RenderFrameHost* viewer = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    viewer = content::ChildFrameAt(workspace, 0);
    return viewer &&
           viewer->GetLastCommittedOrigin() == url::Origin::Create(viewer_url);
  }));
  EXPECT_FALSE(viewer->IsErrorDocument());
}

// Opting into subdomains hands the workspace config every otherwise unclaimed
// host under its own, so it has to turn down the shapes it does not serve
// rather than serving a workspace for them.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       UnrecognizedWorkspaceHostsDoNotLoad) {
  const std::string prefix = base::StrCat(
      {content::kChromeUIUntrustedScheme, url::kStandardSchemeSeparator});
  for (const GURL& url : {
           // The registered host belongs to no workspace.
           GURL(base::StrCat({prefix, kAIChatLeoWorkspaceUIHost})),
           // Too deep to be a workspace, and no viewer prefix.
           GURL(base::StrCat({prefix, "a.b", kAIChatLeoWorkspaceUIHostSuffix})),
           // A viewer belongs to exactly one workspace, at a fixed depth.
           GURL(base::StrCat({prefix, kAIChatLeoWorkspaceViewUIHostPrefix,
                              "a.b", kAIChatLeoWorkspaceUIHostSuffix})),
           GURL(base::StrCat({prefix, kAIChatLeoWorkspaceViewUIHostPrefix,
                              kAIChatLeoWorkspaceViewUIHostPrefix, "abc",
                              kAIChatLeoWorkspaceUIHostSuffix})),
       }) {
    EXPECT_FALSE(NavigateActiveTabAndGetSuccess(url)) << url;
    content::WebContents* web_contents =
        browser()->tab_strip_model()->GetActiveWebContents();
    EXPECT_FALSE(web_contents->IsCrashed()) << url;
    EXPECT_FALSE(web_contents->GetWebUI()) << url;
  }
}

// A workspace's label is an opaque id, so it is the host's shape that makes it
// a workspace's, never what the label reads as: the host that looks like a
// viewer of the workspace host is just a workspace whose id happens to be
// "view".
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentBrowserTest,
                       WorkspaceIdIsNotInterpreted) {
  const GURL url(base::StrCat(
      {content::kChromeUIUntrustedScheme, url::kStandardSchemeSeparator,
       kAIChatLeoWorkspaceViewUIHostPrefix, kAIChatLeoWorkspaceUIHost}));
  EXPECT_TRUE(NavigateActiveTabAndGetSuccess(url)) << url;
  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));
  // The host is a workspace (`view.` is its id), so it is served the
  // workspace bundle, not the viewer one.
  EXPECT_EQ(u"Leo Workspace", web_contents->GetTitle());
}

// Fixture for the page-side half of the pipeline, which needs WebMCP so that
// the workspace page can register its tools.
class WorkspaceAssociatedContentWebMcpBrowserTest
    : public WorkspaceAssociatedContentBrowserTest {
 public:
  WorkspaceAssociatedContentWebMcpBrowserTest()
      : WorkspaceAssociatedContentBrowserTest(/*enable_web_mcp=*/true) {}

#if BUILDFLAG(IS_WIN)
  // %TEMP% is under %LOCALAPPDATA%, which the File System Access blocklist
  // blocks child access to, so move the latter for the tests' folders to work.
  void SetUpOnMainThread() override {
    WorkspaceAssociatedContentBrowserTest::SetUpOnMainThread();
    base::ScopedAllowBlockingForTesting allow_blocking;
    local_app_data_override_.emplace(base::DIR_LOCAL_APP_DATA);
    permission_context()->ResetBlockPathsForTesting();
  }
#endif  // BUILDFLAG(IS_WIN)

 protected:
  static void ExpectToolsRequirePermission(WorkspaceAssociatedContent* content,
                                           bool expected) {
    base::test::TestFuture<std::vector<std::unique_ptr<Tool>>> tools;
    content->GetContentTools(tools.GetCallback());
    ASSERT_FALSE(tools.Get().empty());
    auto tool_use = mojom::ToolUseEvent::New();
    for (const auto& tool : tools.Get()) {
      EXPECT_EQ(expected,
                std::holds_alternative<mojom::PermissionChallengePtr>(
                    tool->RequiresUserInteractionBeforeHandling(*tool_use)))
          << tool->Name();
    }
  }

#if BUILDFLAG(IS_WIN)
 private:
  std::optional<base::ScopedPathOverride> local_app_data_override_;
#endif
};

// The workspace page registers its file tools via WebMCP from the
// per-workspace subdomain it is served from.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentWebMcpBrowserTest,
                       PageCanRegisterToolsFromItsOwnSubdomain) {
  auto* content = CreateContent(CreateWorkspaceFolder());
  content::WebContents* web_contents = content->GetWebContentsForTesting();
  ASSERT_TRUE(content::WaitForLoadStop(web_contents));
  ASSERT_EQ(content->page_url(), web_contents->GetLastCommittedURL());

  // registerTool() rejects when WebMCP isn't allowed for the document, so the
  // promise resolving is the assertion here.
  EXPECT_EQ("registered", content::EvalJs(web_contents, R"JS(
      (async () => {
        await document.modelContext.registerTool({
          name: 'test_tool',
          description: 'A tool registered by the test',
          execute: async () => 'ok',
        });
        return 'registered';
      })()
  )JS"));
}

// Content tools attached during a generation are read as soon as the page is
// ready and attaches them (see AssociatedContentManager::
// OnToolsAttachedChanged), so all of the page's tools must have been registered
// by then, even though each registration is a round trip to the browser.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentWebMcpBrowserTest,
                       RegistersAllToolsByThePageBeingReady) {
  // An empty workspace, as AttachWorkspaceTool creates. Owned here rather than
  // by the fixture, as it's sent no folder, so saves no handle to IndexedDB
  // until one of its tools runs.
  auto content = std::make_unique<WorkspaceAssociatedContent>(
      /*folder_path=*/std::nullopt, browser()->GetProfile(), base::DoNothing());

  ASSERT_TRUE(base::test::RunUntil([&] { return content->tools_attached(); }));

  base::test::TestFuture<std::vector<std::unique_ptr<Tool>>> tools;
  content->GetContentTools(tools.GetCallback());
  std::vector<std::string> names;
  for (const auto& tool : tools.Get()) {
    names.emplace_back(tool->Name());
  }
  std::vector<std::string> expected = {
      "view",        "str_replace_based_edit_tool",
      "grep",        "glob",
      "append_file", "delete_file"};
#if BUILDFLAG(ENABLE_PRINTING)
  // Only offered where the browser can print.
  expected.push_back("html_to_pdf");
#endif
#if BUILDFLAG(ENABLE_PDF)
  // Only offered where the browser can read PDFs.
  expected.push_back("pdf_to_text");
#endif
  EXPECT_THAT(names, ::testing::UnorderedElementsAreArray(expected));
}

// An empty workspace can only reach its own OPFS, so its tools run without
// asking.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentWebMcpBrowserTest,
                       OpfsWorkspaceToolsDoNotRequirePermission) {
  // Owned here, as in RegistersAllToolsByThePageBeingReady.
  auto content = std::make_unique<WorkspaceAssociatedContent>(
      /*folder_path=*/std::nullopt, browser()->GetProfile(), base::DoNothing());
  ASSERT_TRUE(base::test::RunUntil([&] { return content->tools_attached(); }));
  ExpectToolsRequirePermission(content.get(), false);
}

// A workspace with a user-picked folder can change real files, so its tools
// still ask.
IN_PROC_BROWSER_TEST_F(
    WorkspaceAssociatedContentWebMcpBrowserTest,
    FolderWorkspaceToolsRequirePermissionUntilAccessIsRemoved) {
  auto* content = CreateContent(CreateWorkspaceFolder());
  ASSERT_TRUE(WaitForStoredHandle(content));
  ASSERT_TRUE(base::test::RunUntil([&] { return content->tools_attached(); }));
  ExpectToolsRequirePermission(content, true);

  // Unchecking "Allow on every visit" keeps the access for this session.
  permission_context()->RemoveOriginExtendedPermissionByUser(
      content->GetOrigin());
  EXPECT_EQ("granted",
            GetFolderPermission(content->GetWebContentsForTesting()));
  ExpectToolsRequirePermission(content, true);

  // Without the folder, they can only reach the workspace's own OPFS.
  permission_context()->RevokeGrants(content->GetOrigin());
  ExpectToolsRequirePermission(content, false);
}

// Attaching a folder makes Leo work in it, whichever workspace the conversation
// had before.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentWebMcpBrowserTest,
                       ToolsRunInTheNewestWorkspace) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  ConversationHandler* conversation =
      AIChatServiceFactory::GetForBrowserContext(browser()->GetProfile())
          ->CreateConversation();
  // Keeps the conversation loaded.
  mojo::PendingReceiver<mojom::ConversationUI> client;
  conversation->Bind(client.InitWithNewPipeAndPassRemote());
  auto* manager = conversation->associated_content_manager();
  auto attach = [&](std::optional<base::FilePath> folder) {
    auto workspace = std::make_unique<WorkspaceAssociatedContent>(
        std::move(folder), browser()->GetProfile(), base::DoNothing());
    auto* content = workspace.get();
    manager->AddOwnedContent(std::move(workspace));
    return content;
  };
  // Appends to a file with the only tool there is for it.
  auto append = [&](WorkspaceAssociatedContent* newest, std::string_view text) {
    EXPECT_TRUE(base::test::RunUntil([&] { return newest->tools_attached(); }));
    base::test::TestFuture<void> loaded;
    manager->UpdateToolsForNewGenerationLoop(loaded.GetCallback());
    EXPECT_TRUE(loaded.Wait());
    std::vector<base::WeakPtr<Tool>> tools = manager->GetTools();
    std::erase_if(
        tools, [](const auto& tool) { return tool->Name() != "append_file"; });
    ASSERT_EQ(1u, tools.size());
    base::test::TestFuture<Tool::ToolResult, Tool::ToolArtifacts> result;
    tools[0]->UseTool(
        base::StrCat({R"({"path": "hello.txt", "content": ")", text, R"("})"}),
        result.GetCallback());
    EXPECT_TRUE(result.Wait());
  };
  auto read = [](const base::FilePath& folder) {
    std::string contents;
    EXPECT_TRUE(
        base::ReadFileToString(folder.AppendASCII("hello.txt"), &contents));
    return contents;
  };
  const base::FilePath folder = CreateWorkspaceFolder();
  const base::FilePath other_folder = CreateWorkspaceFolder();

  // Leo's own workspace, then a folder.
  append(attach(std::nullopt), " private");
  EXPECT_EQ("hello world", read(folder));
  auto* attached = attach(folder);
  append(attached, " 1");
  EXPECT_EQ("hello world 1", read(folder));

  // The same folder again, after its access was removed.
  permission_context()->RevokeGrants(attached->GetOrigin());
  append(attach(folder), " 2");
  EXPECT_EQ("hello world 1 2", read(folder));

  // A different folder.
  append(attach(other_folder), " 3");
  EXPECT_EQ("hello world 3", read(other_folder));
  EXPECT_EQ("hello world 1 2", read(folder));
}

// The viewer has no tools of its own. It is a cross-origin iframe without
// allow="tools", so the "tools" permissions policy must block it.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentWebMcpBrowserTest,
                       ViewerCannotRegisterTools) {
  auto* content = CreateContent(CreateWorkspaceFolder());
  content::WebContents* web_contents = content->GetWebContentsForTesting();
  ASSERT_TRUE(content::WaitForLoadStop(web_contents));
  ASSERT_TRUE(FrameLoads(web_contents, ViewerURL(content->page_url())));

  content::RenderFrameHost* viewer =
      content::ChildFrameAt(web_contents->GetPrimaryMainFrame(), 0);
  ASSERT_TRUE(viewer);
  EXPECT_EQ("NotAllowedError", content::EvalJs(viewer, R"JS(
      (async () => {
        try {
          await document.modelContext.registerTool({
            name: 'test_tool',
            description: 'A tool the viewer must not be able to register',
            execute: async () => 'ok',
          });
          return 'registered';
        } catch (error) {
          return error.name;
        }
      })()
  )JS"));
}

}  // namespace ai_chat

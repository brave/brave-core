// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/ai_chat_ui.h"

#include <memory>
#include <utility>

#include "base/check.h"
#include "base/check_op.h"
#include "base/feature_list.h"
#include "brave/browser/ai_chat/ai_chat_service_factory.h"
#include "brave/browser/ai_chat/model_service_factory.h"
#include "brave/browser/ai_chat/tab_tracker_service_factory.h"
#include "brave/browser/ui/side_panel/ai_chat/ai_chat_full_page_link_observer.h"
#include "brave/browser/ui/side_panel/ai_chat/ai_chat_side_panel_utils.h"
#include "brave/browser/ui/webui/ai_chat/ai_chat_remote_models_visibility_observer.h"
#include "brave/browser/ui/webui/ai_chat/ai_chat_ui_page_handler.h"
#include "brave/browser/ui/webui/brave_webui_source.h"
#include "brave/components/ai_chat/core/browser/ai_chat_service.h"
#include "brave/components/ai_chat/core/browser/bookmarks_page_handler.h"
#include "brave/components/ai_chat/core/browser/constants.h"
#include "brave/components/ai_chat/core/browser/model_service.h"
#include "brave/components/ai_chat/core/browser/tab_tracker_service.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/dictation.mojom.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/ai_chat/resources/grit/ai_chat_ui_generated_map.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/version_info/version_info.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/webui/favicon_source.h"
#include "chrome/browser/ui/webui/theme_source.h"
#include "components/favicon_base/favicon_url_parser.h"
#include "components/grit/brave_components_resources.h"
#include "components/grit/brave_components_webui_strings.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/webui/mojo_web_ui_controller.h"
#include "ui/webui/webui_util.h"

#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/webui/ai_chat/dictation_handler.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#else
#include "chrome/browser/ui/android/tab_model/tab_model.h"
#include "chrome/browser/ui/android/tab_model/tab_model_list.h"
#endif

#if BUILDFLAG(IS_ANDROID)
namespace {
content::WebContents* GetActiveWebContents(content::BrowserContext* context) {
  TabModel* active_model = nullptr;
  TabModelList::ForEach(Profile::FromBrowserContext(context),
                        [&](TabModel* model) {
                          if (!model->IsActiveModel()) {
                            return true;
                          }
                          active_model = model;
                          return false;
                        });
  if (!active_model) {
    return nullptr;
  }

  auto* active_contents = active_model->GetActiveWebContents();
  if (!active_contents) {
    return nullptr;
  }
  DCHECK_EQ(active_contents->GetBrowserContext(), context);
  return active_contents;
}
}  // namespace
#endif

AIChatUI::AIChatUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui), profile_(Profile::FromWebUI(web_ui)) {
  CHECK(profile_);
  DCHECK(profile_->IsRegularProfile());

  // Create a URLDataSource and add resources.
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kAIChatUIHost);

  webui::SetupWebUIDataSource(source, kAiChatUiGenerated, IDR_AI_CHAT_UI_HTML);

  source->AddResourcePath("styles.css", IDR_AI_CHAT_UI_CSS);
  source->AddResourcePath("manifest.webmanifest", IDR_AI_CHAT_UI_MANIFEST);
  source->AddResourcePath("pwa_icon.svg", IDR_AI_CHAT_UI_PWA_ICON);

  source->AddLocalizedStrings(webui::kAiChatStrings);

  constexpr bool kIsMobile = BUILDFLAG(IS_ANDROID) || BUILDFLAG(IS_IOS);
  source->AddBoolean("isMobile", kIsMobile);
  source->AddBoolean("isHistoryEnabled",
                     ai_chat::features::IsAIChatHistoryEnabled());
  source->AddBoolean(
      "isThreadsEnabled",
      base::FeatureList::IsEnabled(ai_chat::features::kAIChatThreads));
  source->AddBoolean("isAIChatAgentProfileFeatureEnabled",
                     ai_chat::features::IsAIChatAgentProfileEnabled());
  source->AddBoolean("isAIChatAgentProfile", profile_->IsAIChatAgent());
  source->AddBoolean("isConversationShareEnabled",
                     base::FeatureList::IsEnabled(
                         ai_chat::features::kAIChatConversationShare));
  source->AddBoolean(
      "isAIChatExportJSONEnabled",
      base::FeatureList::IsEnabled(ai_chat::features::kAIChatExportJSON));
  // Brave client version, used to tag serialized conversations for sharing.
  source->AddString("braveVersion",
                    version_info::GetBraveVersionWithoutChromiumMajorVersion());
  source->AddBoolean(
      "isWorkspaceToolsEnabled",
      base::FeatureList::IsEnabled(ai_chat::features::kAIChatWorkspaceTools));
  source->AddBoolean(
      "isWorkspaceNativeDirectoriesEnabled",
      base::FeatureList::IsEnabled(ai_chat::features::kAIChatWorkspaceTools) &&
          ai_chat::features::kWorkspaceNativeDirectories.Get());

  web_ui->AddRequestableScheme(content::kChromeUIUntrustedScheme);
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ScriptSrc,
      "script-src 'self' chrome://resources;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::StyleSrc,
      "style-src 'self' 'unsafe-inline' chrome://resources chrome://theme;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ImgSrc,
      "img-src 'self' blob: chrome://resources chrome://favicon2;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FontSrc,
      "font-src 'self' chrome://resources;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ChildSrc,
      absl::StrFormat("child-src %s;", kAIChatUntrustedConversationUIURL));
  // Allow framing workspace pages in the lightbox for viewing workspace files.
  // Workspaces live at chrome-untrusted://<uuid>.leo-workspace origins.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameSrc,
      absl::StrFormat("frame-src %s chrome-untrusted://*.%s;",
                      kAIChatUntrustedConversationUIURL,
                      ai_chat::kAIChatLeoWorkspaceUIHost));

  content::URLDataSource::Add(
      profile_, std::make_unique<FaviconSource>(
                    profile_, chrome::FaviconUrlFormat::kFavicon2));
  content::URLDataSource::Add(profile_,
                              std::make_unique<ThemeSource>(profile_));

  // Links in a conversation are plain anchors, so the browser opens them
  // without going through any AI Chat handler. Watch for that so a full-page
  // conversation can move into the side panel and let the link take its place.
  if (base::FeatureList::IsEnabled(
          ai_chat::features::kAIChatMoveFullPageToSidePanel)) {
    full_page_link_observer_ =
        std::make_unique<ai_chat::AIChatFullPageLinkObserver>(
            web_ui->GetWebContents());
  }

  // Tells `ModelService` when this surface is visible, so it knows when to
  // fetch/refresh the remote model list.
  remote_models_visibility_observer_ =
      std::make_unique<ai_chat::AIChatRemoteModelsVisibilityObserver>(
          web_ui->GetWebContents(),
          ai_chat::ModelServiceFactory::GetForBrowserContext(profile_));
}

AIChatUI::~AIChatUI() = default;

void AIChatUI::BindInterface(
    mojo::PendingReceiver<ai_chat::mojom::AIChatUIHandler> receiver) {
  // We call ShowUI() before creating the PageHandler object so that
  // the WebContents is added to a Browser which we can get a reference
  // to and provide to the PageHandler.
  if (embedder_) {
    embedder_->ShowUI();
  }
  // Get the WebContents which SidePanel mode should be associated with
  content::WebContents* web_contents = nullptr;
#if !BUILDFLAG(IS_ANDROID)
  BrowserWindowInterface* browser =
      ai_chat::GetBrowserForWebContents(web_ui()->GetWebContents());
  if (browser) {
    TabStripModel* tab_strip_model = browser->GetTabStripModel();
    if (tab_strip_model) {
      // If this WebUI is a main tab, we never want to be associated with
      // the active tab
      if (tab_strip_model->GetIndexOfWebContents(web_ui()->GetWebContents()) ==
          TabStripModel::kNoTab) {
        web_contents = tab_strip_model->GetActiveWebContents();
      }
    }
  }
#else
  web_contents = GetActiveWebContents(profile_);
#endif
  // Don't associate with the WebUI's WebContents
  if (web_contents == web_ui()->GetWebContents()) {
    web_contents = nullptr;
  }
  page_handler_ = std::make_unique<ai_chat::AIChatUIPageHandler>(
      web_ui()->GetWebContents(), web_contents, profile_, std::move(receiver)
#if !BUILDFLAG(IS_ANDROID)
                                                              ,
      browser ? browser->tab_strip_model() : nullptr
#endif
  );
}

void AIChatUI::BindInterface(
    mojo::PendingReceiver<ai_chat::mojom::Service> receiver) {
  ai_chat::AIChatServiceFactory::GetForBrowserContext(profile_)->Bind(
      std::move(receiver));
}

void AIChatUI::BindInterface(
    mojo::PendingReceiver<ai_chat::mojom::ParentUIFrame>
        parent_ui_frame_receiver) {
  CHECK(page_handler_);
  page_handler_->BindParentUIFrameFromChildFrame(
      std::move(parent_ui_frame_receiver));
}

void AIChatUI::BindInterface(
    mojo::PendingReceiver<ai_chat::mojom::TabTrackerService> pending_receiver) {
  auto* service =
      ai_chat::TabTrackerServiceFactory::GetForBrowserContext(profile_);
  CHECK(service);

  service->Bind(std::move(pending_receiver));
}

void AIChatUI::BindInterface(
    mojo::PendingReceiver<ai_chat::mojom::BookmarksPageHandler>
        pending_receiver) {
  bookmarks_page_handler_ = std::make_unique<ai_chat::BookmarksPageHandler>(
      BookmarkModelFactory::GetForBrowserContext(profile_),
      std::move(pending_receiver));
}

void AIChatUI::BindInterface(
    mojo::PendingReceiver<ai_chat::mojom::HistoryUIHandler> pending_receiver) {
  history_ui_handler_ = std::make_unique<ai_chat::HistoryUIHandler>(
      std::move(pending_receiver), HistoryServiceFactory::GetForProfile(
                                       Profile::FromBrowserContext(profile_),
                                       ServiceAccessType::EXPLICIT_ACCESS));
  CHECK(history_ui_handler_);
}

#if !BUILDFLAG(IS_ANDROID)
void AIChatUI::BindInterface(
    mojo::PendingReceiver<ai_chat::mojom::DictationHandler> pending_receiver) {
  dictation_handler_ = std::make_unique<ai_chat::DictationHandler>(
      *profile_, *g_browser_process->local_state(),
      std::move(pending_receiver));
}
#endif  // !BUILDFLAG(IS_ANDROID)

bool AIChatUIConfig::IsWebUIEnabled(content::BrowserContext* browser_context) {
  return ai_chat::IsAIChatEnabled(
             user_prefs::UserPrefs::Get(browser_context)) &&
         Profile::FromBrowserContext(browser_context)->IsRegularProfile();
}

#if BUILDFLAG(IS_ANDROID)
std::unique_ptr<content::WebUIController> AIChatUIConfig::CreateWebUIController(
    content::WebUI* web_ui,
    const GURL& url) {
  return std::make_unique<AIChatUI>(web_ui);
}
#endif  // #if BUILDFLAG(IS_ANDROID)

#if !BUILDFLAG(IS_ANDROID)
AIChatUIConfig::AIChatUIConfig()
    : DefaultTopChromeWebUIConfig(content::kChromeUIScheme,
                                  kAIChatUIHost,
                                  ProcessModel::kDedicatedProcess) {}
#else
AIChatUIConfig::AIChatUIConfig()
    : WebUIConfig(content::kChromeUIScheme, kAIChatUIHost) {}
#endif  // #if !BUILDFLAG(IS_ANDROID)

WEB_UI_CONTROLLER_TYPE_IMPL(AIChatUI)

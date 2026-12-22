/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/webui/tab_search/tab_search_page_handler.h"

#include <memory>
#include <optional>

#include "base/check.h"
#include "base/check_op.h"
#include "base/containers/flat_map.h"
#include "base/containers/map_util.h"
#include "base/containers/to_vector.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/initial_webui/window_creation.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/grit/brave_components_strings.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/sessions/core/session_id.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/origin.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/browser/ai_chat/ai_chat_service_factory.h"
#include "brave/components/ai_chat/core/browser/ai_chat_service.h"
#include "brave/components/ai_chat/core/browser/constants.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/types.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/browser/history_embeddings/history_embeddings_service_factory.h"
#include "brave/browser/history_embeddings/history_embeddings_utils.h"
#include "brave/browser/history_embeddings/open_tab_search.h"
#include "brave/components/history_embeddings/content/history_embeddings_service.h"
#include "brave/components/history_embeddings/content/open_tab_passages.h"
#include "brave/components/history_embeddings/core/history_embeddings_search.h"
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)

#include <chrome/browser/ui/webui/tab_search/tab_search_page_handler.cc>

TabSearchPageHandler::TabSearchPageHandler(
    mojo::PendingReceiver<tab_search::mojom::PageHandler> receiver,
    mojo::PendingRemote<tab_search::mojom::Page> page,
    content::WebUI* web_ui,
    TopChromeWebUIController* webui_controller,
    MetricsReporter* metrics_reporter,
    bool log_metrics)
    : TabSearchPageHandler_ChromiumImpl(std::move(receiver),
                                        std::move(page),
                                        web_ui,
                                        webui_controller,
                                        metrics_reporter,
                                        log_metrics) {
#if BUILDFLAG(ENABLE_AI_CHAT)
  Profile* profile = Profile::FromWebUI(web_ui_);
  brave_pref_change_registrar_.Init(profile->GetPrefs());
  brave_pref_change_registrar_.Add(
      ai_chat::prefs::kBraveAIChatTabOrganizationEnabled,
      base::BindRepeating(
          &TabSearchPageHandler::OnTabOrganizationFeaturePrefChanged,
          base::Unretained(this), profile));
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
}

TabSearchPageHandler::~TabSearchPageHandler() = default;

#if BUILDFLAG(ENABLE_AI_CHAT)
void TabSearchPageHandler::OnTabOrganizationFeaturePrefChanged(
    Profile* profile) {
  page_->TabFocusEnabledChanged(
      ai_chat::AIChatServiceFactory::GetForBrowserContext(profile) &&
      ai_chat::features::IsTabOrganizationEnabled() &&
      profile->GetPrefs()->GetBoolean(
          ai_chat::prefs::kBraveAIChatTabOrganizationEnabled));
  page_->TabFocusShowFREChanged(!profile->GetPrefs()->HasPrefPath(
      ai_chat::prefs::kBraveAIChatTabOrganizationEnabled));
}

void TabSearchPageHandler::GetTabsForAIEngine(
    TabsForAIEngineCallback callback) {
  std::vector<ai_chat::Tab> tabs;
  std::vector<GURL> urls;
  auto profile_data = CreateProfileData();
  for (const auto& window : profile_data->windows) {
    for (const auto& tab : window->tabs) {
      if (!tab->url.SchemeIsHTTPOrHTTPS()) {
        continue;
      }

      // It should be safe to use url::Origin::Create() here as we are only
      // handling HTTP/HTTPS tab URLs.
      tabs.push_back(ai_chat::Tab(base::NumberToString(tab->tab_id), tab->title,
                                  url::Origin::Create(tab->url)));
      urls.push_back(tab->url);
    }
  }

#if BUILDFLAG(ENABLE_LOCAL_AI)
  Profile* profile = Profile::FromWebUI(web_ui_);
  if (MaySendPageContent(profile)) {
    auto* history_service = HistoryServiceFactory::GetForProfile(
        profile, ServiceAccessType::EXPLICIT_ACCESS);
    auto* embeddings_service =
        history_embeddings::HistoryEmbeddingsServiceFactory::GetForProfile(
            profile);
    // Passages come from the test override, or from the two services.
    if (tab_passages_fetcher_for_testing_ ||
        (history_service && embeddings_service)) {
      auto on_ready = base::BindOnce(&TabSearchPageHandler::OnTabPassagesReady,
                                     weak_ptr_factory_.GetWeakPtr(),
                                     std::move(tabs), std::move(callback));
      if (tab_passages_fetcher_for_testing_) {
        // Posted, like the real read, so the handler sees production sequencing
        // rather than a synchronous answer, without each test arranging it.
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(tab_passages_fetcher_for_testing_, urls,
                                      std::move(on_ready)));
      } else {
        history_embeddings::GetPassagesForUrls(
            history_service, embeddings_service->AsWeakPtr(), urls,
            ai_chat::kMaxPassagesPerTab, ai_chat::kMaxPassageBytes,
            std::move(on_ready), &query_url_task_tracker_);
      }
      return;
    }
  }
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)

  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(std::move(callback), std::move(tabs)));
}

#if BUILDFLAG(ENABLE_LOCAL_AI)
bool TabSearchPageHandler::MaySendPageContent(Profile* profile) {
  // Sending page excerpts needs its own opt-in, because the history
  // embeddings setting promises on-device-only processing. It additionally
  // requires that setting, since it is what builds the passage index.
  //
  // Off the record, page text from the regular profile's history must never
  // be attached to private-window tabs; the embeddings service is
  // original-only so this is belt and braces, but the prefs alone would say
  // yes here.
  // Reading the pref before it is registered is fatal, and registration is
  // conditional on the AI Chat feature being on at runtime.
  return !profile->IsOffTheRecord() && ai_chat::features::IsAIChatEnabled() &&
         profile->GetPrefs()->GetBoolean(
             ai_chat::prefs::kBraveAIChatTabOrganizationSendPageContent) &&
         history_embeddings::IsHistoryEmbeddingsEnabledForProfile(profile);
}

void TabSearchPageHandler::OnTabPassagesReady(
    std::vector<ai_chat::Tab> tabs,
    TabsForAIEngineCallback callback,
    std::vector<std::vector<std::string>> passages_by_tab) {
  CHECK_EQ(tabs.size(), passages_by_tab.size());
  // The reads are asynchronous, so re-check consent before attaching what
  // they returned; the user may have withdrawn it while they were in flight.
  if (!MaySendPageContent(Profile::FromWebUI(web_ui_))) {
    std::move(callback).Run(std::move(tabs));
    return;
  }
  for (size_t i = 0; i < tabs.size(); ++i) {
    tabs[i].passages = std::move(passages_by_tab[i]);
  }
  std::move(callback).Run(std::move(tabs));
}
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)

tab_search::mojom::ErrorPtr TabSearchPageHandler::GetError(
    ai_chat::mojom::APIError api_error) {
  Profile* profile = Profile::FromWebUI(web_ui_);
  ai_chat::AIChatService* ai_chat_service =
      ai_chat::AIChatServiceFactory::GetForBrowserContext(profile);
  CHECK(ai_chat_service);

  tab_search::mojom::ErrorPtr error = tab_search::mojom::Error::New();
  if (api_error == ai_chat::mojom::APIError::RateLimitReached ||
      api_error == ai_chat::mojom::APIError::ModelRateLimitReached) {
    bool is_premium = ai_chat_service->IsPremiumStatus();
    int message_id = IDS_CHAT_UI_RATE_LIMIT_REACHED_DESC;
    if (is_premium) {
      message_id =
          api_error == ai_chat::mojom::APIError::ModelRateLimitReached
              ? IDS_CHAT_UI_ERROR_MODEL_RATE_LIMIT
              : IDS_CHAT_UI_ERROR_RATE_LIMIT;
    }
    error->message = l10n_util::GetStringUTF8(message_id);
    error->rate_limited_info =
        tab_search::mojom::RateLimitedInfo::New(is_premium);
  } else if (api_error == ai_chat::mojom::APIError::ConnectionIssue) {
    error->message = l10n_util::GetStringUTF8(IDS_CHAT_UI_ERROR_NETWORK);
  } else {
    error->message = l10n_util::GetStringUTF8(IDS_CHAT_UI_ERROR_INTERNAL);
  }

  return error;
}

void TabSearchPageHandler::GetSuggestedTopics(
    GetSuggestedTopicsCallback callback) {
  GetTabsForAIEngine(
      base::BindOnce(&TabSearchPageHandler::OnTabsReadyForSuggestedTopics,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void TabSearchPageHandler::OnTabsReadyForSuggestedTopics(
    GetSuggestedTopicsCallback callback,
    std::vector<ai_chat::Tab> tabs) {
  ai_chat::AIChatService* ai_chat_service =
      ai_chat::AIChatServiceFactory::GetForBrowserContext(
          Profile::FromWebUI(web_ui_));
  // Must be available as related UI is only shown if the service is
  // available.
  CHECK(ai_chat_service);
  ai_chat_service->GetSuggestedTopics(
      tabs,
      base::BindOnce(&TabSearchPageHandler::OnGetSuggestedTopics,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void TabSearchPageHandler::OnGetSuggestedTopics(
    GetSuggestedTopicsCallback callback,
    base::expected<std::vector<std::string>, ai_chat::mojom::APIError> result) {
  if (!result.has_value()) {
    std::move(callback).Run({}, GetError(result.error()));
    return;
  }

  std::move(callback).Run(*result, nullptr);
}

void TabSearchPageHandler::GetFocusTabs(const std::string& topic,
                                        GetFocusTabsCallback callback) {
  original_tabs_info_by_window_.clear();

  GetTabsForAIEngine(base::BindOnce(
      &TabSearchPageHandler::OnTabsReadyForFocusTabs,
      weak_ptr_factory_.GetWeakPtr(), topic, std::move(callback)));
}

void TabSearchPageHandler::OnTabsReadyForFocusTabs(
    const std::string& topic,
    GetFocusTabsCallback callback,
    std::vector<ai_chat::Tab> tabs) {
  ai_chat::AIChatService* ai_chat_service =
      ai_chat::AIChatServiceFactory::GetForBrowserContext(
          Profile::FromWebUI(web_ui_));
  // Must be available as related UI is only shown if the service is
  // available.
  CHECK(ai_chat_service);
  ai_chat_service->GetFocusTabs(
      tabs, topic,
      base::BindOnce(&TabSearchPageHandler::OnGetFocusTabs,
                     weak_ptr_factory_.GetWeakPtr(), topic,
                     std::move(callback)));
}

void TabSearchPageHandler::OnGetFocusTabs(
    const std::string& topic,
    GetFocusTabsCallback callback,
    base::expected<std::vector<std::string>, ai_chat::mojom::APIError> result) {
  if (!result.has_value()) {
    std::move(callback).Run(false, GetError(result.error()));
    return;
  }

  // Move all tabs from normal browser window to a new window.
  std::vector<tabs::TabInterface*> tabs_before_move;
  for (const auto& tab_id_str : *result) {
    int tab_id = 0;
    if (!base::StringToInt(tab_id_str, &tab_id)) {
      continue;
    }

    tabs::TabInterface* tab = GetTabInterface(tab_id);
    if (!tab) {
      continue;
    }

    // Store all tab before move to preserve the index.
    tabs_before_move.push_back(tab);
    // Store old window ID (session ID), tab ID, and tab strip index for
    // undo.
    int tab_index =
        tab->GetBrowserWindowInterface()->GetTabStripModel()->GetIndexOfTab(
            tab);
    original_tabs_info_by_window_[tab->GetBrowserWindowInterface()
                                      ->GetSessionID()]
        .push_back({tab_id, tab_index});
  }

  if (tabs_before_move.empty()) {
    std::move(callback).Run(false, nullptr);
    return;
  }

  auto create_params =
      BrowserWindowCreateParams(Profile::FromWebUI(web_ui_), true);
  create_params.user_title = topic;
  auto* new_browser = initial_webui::CreateBrowserWindowAndRecordCreationSource(
      std::move(create_params),
      initial_webui::NewWindowCreationSource::kMoveTabsToNewWindow);
  for (auto* tab : tabs_before_move) {
    int tab_index =
        tab->GetBrowserWindowInterface()->GetTabStripModel()->GetIndexOfTab(
            tab);

    std::unique_ptr<tabs::TabModel> detached_tab_model =
        tab->GetBrowserWindowInterface()
            ->GetTabStripModel()
            ->DetachTabAtForInsertion(tab_index);
    new_browser->GetTabStripModel()->AppendTab(std::move(detached_tab_model),
                                               false /* foreground */);
  }
  BrowserWindow::FromBrowser(new_browser)->Show();

  std::move(callback).Run(true, nullptr);
}

void TabSearchPageHandler::UndoFocusTabs(UndoFocusTabsCallback callback) {
  for (auto& iter : original_tabs_info_by_window_) {
    // Find the browser with the session ID (key).
    BrowserWindowInterface* target = nullptr;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&target, &iter, this](BrowserWindowInterface* bwi) {
          if (!ShouldTrackBrowser(profile_, bwi)) {
            return true;
          }

          if (bwi->GetSessionID() == iter.first) {
            target = bwi;
          }
          return target == nullptr;
        });

    if (!target) {
      continue;
    }

    // Sort the tabs info by index in ascending order to ensure tabs are
    // inserted in the correct order.
    std::ranges::sort(iter.second, [](const TabInfo& a, const TabInfo& b) {
      return a.index < b.index;
    });

    for (const auto& tab_info : iter.second) {
      // Find the moved tab.
      tabs::TabInterface* tab = GetTabInterface(tab_info.tab_id);
      if (!tab) {
        continue;
      }

      int tab_index =
          tab->GetBrowserWindowInterface()->GetTabStripModel()->GetIndexOfTab(
              tab);

      std::unique_ptr<tabs::TabModel> detached_tab_model =
          tab->GetBrowserWindowInterface()
              ->GetTabStripModel()
              ->DetachTabAtForInsertion(tab_index);
      target->GetTabStripModel()->InsertDetachedTabAt(
          tab_info.index, std::move(detached_tab_model), AddTabTypes::ADD_NONE);
    }
  }

  original_tabs_info_by_window_.clear();
  std::move(callback).Run();
}

void TabSearchPageHandler::OpenLeoGoPremiumPage() {
  OpenURLInNewTab(GURL(ai_chat::kLeoGoPremiumUrl));
}

void TabSearchPageHandler::OpenLearnMorePage() {
  OpenURLInNewTab(GURL(ai_chat::kTabOrganizationLearnMoreUrl));
}

void TabSearchPageHandler::OpenURLInNewTab(const GURL& url) {
  NavigateParams params(Profile::FromWebUI(web_ui_), url,
                        ui::PageTransition::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
}

void TabSearchPageHandler::SetTabFocusEnabled() {
  Profile::FromWebUI(web_ui_)->GetPrefs()->SetBoolean(
      ai_chat::prefs::kBraveAIChatTabOrganizationEnabled, true);
}

void TabSearchPageHandler::GetTabFocusShowFRE(
    GetTabFocusShowFRECallback callback) {
  std::move(callback).Run(!Profile::FromWebUI(web_ui_)->GetPrefs()->HasPrefPath(
      ai_chat::prefs::kBraveAIChatTabOrganizationEnabled));
}
#else   // !BUILDFLAG(ENABLE_AI_CHAT)
// Stub implementations when AI Chat is disabled
void TabSearchPageHandler::GetSuggestedTopics(
    GetSuggestedTopicsCallback callback) {
  std::move(callback).Run({}, nullptr);
}

void TabSearchPageHandler::GetFocusTabs(const std::string& topic,
                                        GetFocusTabsCallback callback) {
  std::move(callback).Run(false, nullptr);
}

void TabSearchPageHandler::UndoFocusTabs(UndoFocusTabsCallback callback) {
  std::move(callback).Run();
}

void TabSearchPageHandler::OpenLeoGoPremiumPage() {}

void TabSearchPageHandler::OpenLearnMorePage() {}

void TabSearchPageHandler::SetTabFocusEnabled() {}

void TabSearchPageHandler::GetTabFocusShowFRE(
    GetTabFocusShowFRECallback callback) {
  std::move(callback).Run(false);
}
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#if BUILDFLAG(ENABLE_LOCAL_AI)
void TabSearchPageHandler::SearchTabsByContent(
    const std::string& query,
    SearchTabsByContentCallback callback) {
  Profile* profile = Profile::FromWebUI(web_ui_);
  // The history-embeddings setting is off for this profile, so there's
  // no on-device ranker to consult.
  if (!history_embeddings::IsHistoryEmbeddingsEnabledForProfile(profile)) {
    std::move(callback).Run({});
    return;
  }
  base::WeakPtr<history_embeddings::HistoryEmbeddingsSearch> embeddings_search;
  if (embeddings_search_for_testing_) {
    embeddings_search = *embeddings_search_for_testing_;
  } else if (auto* service = history_embeddings::
                 HistoryEmbeddingsServiceFactory::GetForProfile(profile)) {
    embeddings_search = service->AsWeakPtr();
  }
  auto* history_service = HistoryServiceFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  // Empty query, or one of the keyed services we depend on is unavailable
  // for this profile (e.g. incognito).
  if (query.empty() || !embeddings_search || !history_service) {
    std::move(callback).Run({});
    return;
  }

  // tab_search only needs the matched tab_ids; drop the rest of the metadata
  // the util carries for its other consumer.
  history_embeddings::SearchOpenTabsByContent(
      profile, history_service, std::move(embeddings_search), query,
      base::BindOnce(
          [](SearchTabsByContentCallback callback,
             std::vector<history_embeddings::OpenTabInfo> tabs) {
            std::move(callback).Run(
                base::ToVector(tabs, &history_embeddings::OpenTabInfo::tab_id));
          },
          std::move(callback)),
      &query_url_task_tracker_);
}
#else   // !BUILDFLAG(ENABLE_LOCAL_AI)
void TabSearchPageHandler::SearchTabsByContent(
    const std::string& query,
    SearchTabsByContentCallback callback) {
  std::move(callback).Run({});
}
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)

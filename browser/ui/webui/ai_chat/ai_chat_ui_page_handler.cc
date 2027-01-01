// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/ai_chat_ui_page_handler.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/barrier_callback.h"
#include "base/check.h"
#include "base/containers/span.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback_forward.h"
#include "base/memory/self_deleting.h"
#include "base/strings/string_view_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "brave/browser/ai_chat/ai_chat_service_factory.h"
#include "brave/browser/brave_tab_helpers.h"
#include "brave/browser/misc_metrics/profile_misc_metrics_service.h"
#include "brave/browser/misc_metrics/profile_misc_metrics_service_factory.h"
#include "brave/browser/ui/side_panel/ai_chat/ai_chat_side_panel_utils.h"
#include "brave/browser/ui/webui/ai_chat/workspace_folder_chooser.h"
#include "brave/components/ai_chat/content/browser/associated_url_content.h"
#include "brave/components/ai_chat/content/browser/workspace_associated_content.h"
#include "brave/components/ai_chat/core/browser/ai_chat_service.h"
#include "brave/components/ai_chat/core/browser/associated_content_manager.h"
#include "brave/components/ai_chat/core/browser/constants.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/ai_chat_urls.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/tab_tracker.mojom.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/screenshot/core/browser/utils.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/singleton_tabs.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/grit/brave_components_webui_strings.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/common/url_constants.h"
#include "net/base/mime_sniffer.h"
#include "printing/printing_utils.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "services/data_decoder/public/mojom/image_decoder.mojom.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/webui/web_ui_util.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_ANDROID)
#include "base/memory/weak_ptr.h"
#include "base/notimplemented.h"
#include "brave/browser/ai_chat/android/pdf_text_extractor_android.h"
#include "brave/browser/ui/android/ai_chat/brave_leo_settings_launcher_helper.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "chrome/browser/android/tab_android.h"
#include "chrome/browser/platform_util.h"
#include "chrome/browser/ui/android/tab_model/tab_model.h"
#include "chrome/browser/ui/android/tab_model/tab_model_list.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_handle.h"
#include "ui/base/base_window.h"
#else
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
#include "brave/browser/ai_chat/ai_chat_agent_profile_helper.h"
#endif

namespace {
constexpr char kURLManagePremium[] = "https://account.brave.com/";
#if BUILDFLAG(IS_ANDROID)
constexpr char kURLManagePlaySubscription[] =
    "https://play.google.com/store/account/subscriptions";
#endif
}  // namespace

namespace ai_chat {

namespace {

// Invokes a callback when the WebContents has finished loading. Note: If the
// WebContents is destroyed before loading is completed, the callback will not
// be invoked.
// The lifetime of this class is tied to the WebContents it is observing - it
// will be destroyed when |WebContentsDestroyed| is called, or when the
// Navigation finishes, whichever happens first.
class WaitForCommit : public content::WebContentsObserver,
                      public base::SelfDeleting {
 public:
  WaitForCommit(
      content::WebContents* contents,
      base::OnceCallback<void(content::WebContents* contents)> on_loaded,
      base::SelfDeletingPassKey key)
      : WebContentsObserver(contents),
        SelfDeleting(key),
        on_loaded_(std::move(on_loaded)) {}

  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (handle->IsInMainFrame() && handle->HasCommitted()) {
      std::move(on_loaded_).Run(web_contents());
      delete this;
    }
  }

  void WebContentsDestroyed() override { delete this; }

 private:
  ~WaitForCommit() override = default;

  base::OnceCallback<void(content::WebContents* contents)> on_loaded_;
};

// Note: we need to ensure the WebContents is loaded before associating content
// with a conversation.
void EnsureWebContentsLoaded(
    content::WebContents* contents,
    base::OnceCallback<void(content::WebContents* contents)> on_loaded) {
  if (!contents->GetController().NeedsReload()) {
    std::move(on_loaded).Run(contents);
    return;
  }

  // Deletes when the load completes or the WebContents is destroyed
  base::MakeSelfDeleting<WaitForCommit>(contents, std::move(on_loaded));
  contents->GetController().LoadIfNecessary();
}

content::WebContents* GetWebContentsFromTabId(int32_t tab_id) {
#if BUILDFLAG(IS_ANDROID)
  TabAndroid* tab = nullptr;
  TabModelList::ForEachAll([&](TabModel* model) {
    const size_t tab_count = model->GetTabCount();
    for (size_t index = 0; index < tab_count; index++) {
      auto* current_tab = model->GetTabAt(index);
      if (tab_id == current_tab->GetAndroidId()) {
        tab = current_tab;
        return false;
      }
    }
    return true;
  });
  if (!tab) {
    return nullptr;
  }

  auto* contents = tab->web_contents();
#else
  auto* tab = tabs::TabInterface::Handle(tab_id).Get();
  if (!tab) {
    return nullptr;
  }
  auto* contents = tab->GetContents();
#endif
  return contents;
}

// Returns true if |file_data| looks like binary rather than text. Uses the same
// heuristic Chromium applies when sniffing text/plain responses: a BOM means
// text, while control bytes (other than common whitespace) mean binary.
bool LooksLikeBinaryFile(base::span<const uint8_t> file_data) {
  const auto sniff_data = file_data.first(
      std::min(file_data.size(), static_cast<size_t>(net::kMaxBytesToSniff)));
  std::string sniffed_mime_type;
  net::SniffMimeType(base::as_string_view(sniff_data), GURL(), "text/plain",
                     net::ForceSniffFileUrlsForHtml::kDisabled,
                     &sniffed_mime_type);
  return sniffed_mime_type != "text/plain";
}

void OnImageDecoded(
    base::OnceCallback<void(std::optional<std::vector<uint8_t>>)> callback,
    const SkBitmap& decoded_bitmap) {
  if (decoded_bitmap.drawsNothing()) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  auto encode_image = base::BindOnce(
      [](const SkBitmap& decoded_bitmap) {
        return gfx::PNGCodec::EncodeBGRASkBitmap(
            screenshot::ScaleDownBitmap(decoded_bitmap), false);
      },
      decoded_bitmap);
  base::ThreadPool::PostTaskAndReplyWithResult(FROM_HERE, {base::MayBlock()},
                                               std::move(encode_image),
                                               std::move(callback));
}

void ProcessImageData(
    data_decoder::DataDecoder* data_decoder,
    const std::vector<uint8_t>& image_data,
    base::OnceCallback<void(std::optional<std::vector<uint8_t>>)> callback) {
  data_decoder::DecodeImage(
      data_decoder, image_data, data_decoder::mojom::ImageCodec::kDefault, true,
      data_decoder::kDefaultMaxSizeInBytes, gfx::Size(),
      base::BindOnce(&OnImageDecoded, std::move(callback)));
}

void OnFaviconRawBitmapAvailable(
    mojom::AIChatUIHandler::GetFaviconDataURLCallback callback,
    const favicon_base::FaviconRawBitmapResult& result) {
  if (!result.is_valid()) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  // Favicons are always stored as PNG (see FaviconSource::GetMimeType).
  std::move(callback).Run(
      webui::GetPngDataUrl(base::span<const uint8_t>(*result.bitmap_data)));
}

}  // namespace

using mojom::CharacterType;
using mojom::ConversationTurn;

AIChatUIPageHandler::ChatContextObserver::ChatContextObserver(
    content::WebContents* web_contents,
    AIChatUIPageHandler& page_handler)
    : content::WebContentsObserver(web_contents), page_handler_(page_handler) {}

AIChatUIPageHandler::ChatContextObserver::~ChatContextObserver() = default;

AIChatUIPageHandler::AIChatUIPageHandler(
    content::WebContents* owner_web_contents,
    content::WebContents* chat_context_web_contents,
    Profile* profile,
    mojo::PendingReceiver<ai_chat::mojom::AIChatUIHandler> receiver
#if !BUILDFLAG(IS_ANDROID)
    ,
    TabStripModel* tab_strip_model
#endif
    )
    : owner_web_contents_(owner_web_contents),
      profile_(profile),
      receiver_(this, std::move(receiver)),
      conversations_are_content_associated_(
          !profile_->IsAIChatAgent() &&
          !features::IsAIChatGlobalSidePanelEverywhereEnabled()) {
  // Standalone mode means Chat is opened as its own tab in the tab strip and
  // not a side panel. chat_context_web_contents is nullptr in that case
  const bool is_standalone = chat_context_web_contents == nullptr;
  auto* profile_metrics =
      misc_metrics::ProfileMiscMetricsServiceFactory::GetServiceForContext(
          profile);
  if (profile_metrics) {
    ai_chat_metrics_ = profile_metrics->GetAIChatMetrics();
  }
  if (!is_standalone) {
#if !BUILDFLAG(IS_ANDROID) && !BUILDFLAG(IS_IOS)
    if (ai_chat_metrics_) {
      ai_chat_metrics_->RecordSidebarUsage();
    }
#endif  // !BUILDFLAG(IS_ANDROID) && !BUILDFLAG(IS_IOS)
    active_chat_tab_helper_ = ai_chat::AIChatTabHelper::From(
        tabs::TabInterface::MaybeGetFromContents(chat_context_web_contents));

    associated_content_delegate_observation_.Observe(
        &active_chat_tab_helper_->web_contents_content());
    chat_context_observer_ =
        std::make_unique<ChatContextObserver>(chat_context_web_contents, *this);
  }
#if !BUILDFLAG(IS_ANDROID)
  if (!is_standalone && tab_strip_model &&
      features::IsAIChatGlobalSidePanelEverywhereEnabled()) {
    tab_strip_model->AddObserver(this);
  }
#endif
}

AIChatUIPageHandler::~AIChatUIPageHandler() = default;

void AIChatUIPageHandler::HandleVoiceRecognition(
    const std::string& conversation_uuid) {
#if BUILDFLAG(IS_ANDROID)
  ai_chat::HandleVoiceRecognition(owner_web_contents_.get(), conversation_uuid);
#endif
}

void AIChatUIPageHandler::ShowSoftKeyboard() {
#if BUILDFLAG(IS_ANDROID)
  ai_chat::HandleShowSoftKeyboard(owner_web_contents_.get());
#endif
}

void AIChatUIPageHandler::ProcessImageFile(
    const std::vector<uint8_t>& file_data,
    const std::string& filename,
    ProcessImageFileCallback callback) {
  ProcessImageData(
      &data_decoder_, file_data,
      base::BindOnce(
          [](const std::string& filename, ProcessImageFileCallback callback,
             std::optional<std::vector<uint8_t>> processed_data) {
            if (!processed_data) {
              std::move(callback).Run(nullptr);
              return;
            }
            auto uploaded_file = ai_chat::mojom::UploadedFile::New(
                filename, processed_data->size(), *processed_data,
                ai_chat::mojom::UploadedFileType::kImage, std::nullopt);
            std::move(callback).Run(std::move(uploaded_file));
          },
          filename, std::move(callback)));
}

void AIChatUIPageHandler::ProcessTextFile(const std::vector<uint8_t>& file_data,
                                          const std::string& filename,
                                          ProcessTextFileCallback callback) {
  // Decide whether the file is text by its content, not its extension.
  if (file_data.size() > mojom::MAX_TEXT_FILE_SIZE_BYTES ||
      LooksLikeBinaryFile(file_data)) {
    std::move(callback).Run(nullptr);
    return;
  }
  // Always load the file as .txt. With the original extension, the MIME type
  // comes from it, and many text formats (e.g. .csv, .bat, .ps1, .ics) map to
  // MIME types Chromium downloads instead of rendering, so extraction fails.
  ExtractAndProcessFile(std::make_unique<TextFileExtractor>(), file_data,
                        FILE_PATH_LITERAL("txt"), filename,
                        mojom::UploadedFileType::kText, std::move(callback));
}

void AIChatUIPageHandler::ProcessPdfFile(const std::vector<uint8_t>& file_data,
                                         const std::string& filename,
                                         ProcessPdfFileCallback callback) {
#if BUILDFLAG(ENABLE_PDF) || BUILDFLAG(IS_ANDROID)
  if (!printing::LooksLikePdf(file_data)) {
    std::move(callback).Run(nullptr);
    return;
  }

#if BUILDFLAG(ENABLE_PDF)
  auto extractor = std::make_unique<PdfTextExtractor>();
#else
  auto extractor = std::make_unique<PdfTextExtractorAndroid>();
#endif  // BUILDFLAG(ENABLE_PDF)
  ExtractAndProcessFile(std::move(extractor), file_data,
                        FILE_PATH_LITERAL("pdf"), filename,
                        mojom::UploadedFileType::kPdf, std::move(callback));
#else
  auto uploaded_file = ai_chat::mojom::UploadedFile::New(
      filename, file_data.size(), file_data,
      ai_chat::mojom::UploadedFileType::kPdf, std::nullopt);
  std::move(callback).Run(std::move(uploaded_file));
#endif  // BUILDFLAG(ENABLE_PDF) || BUILDFLAG(IS_ANDROID)
}

void AIChatUIPageHandler::ExtractAndProcessFile(
    std::unique_ptr<FileTextExtractor> extractor,
    const std::vector<uint8_t>& file_data,
    const base::FilePath::StringType& extension,
    const std::string& filename,
    mojom::UploadedFileType file_type,
    base::OnceCallback<void(mojom::UploadedFilePtr)> callback) {
  auto* extractor_ptr = extractor.get();
  extractors_.push_back(std::move(extractor));
  auto response_data = std::vector<uint8_t>(file_data);
  extractor_ptr->ExtractText(
      profile_, std::vector<uint8_t>(file_data), extension,
      base::BindOnce(&AIChatUIPageHandler::OnFileExtracted,
                     weak_ptr_factory_.GetWeakPtr(), extractor_ptr, filename,
                     std::move(response_data), file_type, std::move(callback)));
}

void AIChatUIPageHandler::OnFileExtracted(
    FileTextExtractor* extractor_ptr,
    std::string filename,
    std::vector<uint8_t> file_data,
    mojom::UploadedFileType file_type,
    base::OnceCallback<void(mojom::UploadedFilePtr)> callback,
    std::optional<std::string> extracted_text) {
  std::erase_if(extractors_, [extractor_ptr](const auto& e) {
    return e.get() == extractor_ptr;
  });
  // Text extraction failure means the file is not text-renderable (e.g.
  // binary). Return null so the frontend does not attach it.
  if (!extracted_text.has_value() &&
      file_type == mojom::UploadedFileType::kText) {
    std::move(callback).Run(nullptr);
    return;
  }
  auto file_size = file_data.size();
  auto uploaded_file = ai_chat::mojom::UploadedFile::New(
      std::move(filename), file_size, std::move(file_data), file_type,
      std::move(extracted_text));
  std::move(callback).Run(std::move(uploaded_file));
}

void AIChatUIPageHandler::GetPluralString(const std::string& key,
                                          int32_t count,
                                          GetPluralStringCallback callback) {
  auto iter = std::ranges::find(webui::kAiChatStrings, key,
                                &webui::LocalizedString::name);
  CHECK(iter != webui::kAiChatStrings.end());
  std::move(callback).Run(l10n_util::GetPluralStringFUTF8(iter->id, count));
}

void AIChatUIPageHandler::GetFaviconDataURL(
    const GURL& page_url,
    GetFaviconDataURLCallback callback) {
  favicon::FaviconService* favicon_service =
      FaviconServiceFactory::GetForProfile(profile_,
                                           ServiceAccessType::EXPLICIT_ACCESS);
  if (!favicon_service) {
    std::move(callback).Run(std::nullopt);
    return;
  }

  favicon_service->GetRawFaviconForPageURL(
      page_url, {favicon_base::IconType::kFavicon}, kFaviconDataURLSizeInPixels,
      // Matches what the UI displays, which comes from the local-storage-only
      // path of FaviconSource (see FaviconSource::StartDataRequest).
      /*fallback_to_host=*/true,
      base::BindOnce(&OnFaviconRawBitmapAvailable, std::move(callback)),
      &favicon_task_tracker_);
}

void AIChatUIPageHandler::ShowWorkspaceFolderPicker(
    const std::string& conversation_uuid,
    ShowWorkspaceFolderPickerCallback callback) {
  if (!base::FeatureList::IsEnabled(features::kAIChatWorkspaceTools) ||
      !owner_web_contents_ || !profile_) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  workspace_folder_chooser_ =
      std::make_unique<WorkspaceFolderChooser>(*owner_web_contents_, *profile_);
  workspace_folder_chooser_->ShowDialog(base::BindOnce(
      &AIChatUIPageHandler::OnWorkspaceFolderChosen,
      weak_ptr_factory_.GetWeakPtr(), conversation_uuid, std::move(callback)));
}

void AIChatUIPageHandler::OnWorkspaceFolderChosen(
    std::string conversation_uuid,
    ShowWorkspaceFolderPickerCallback callback,
    std::optional<base::FilePath> selected) {
  workspace_folder_chooser_.reset();
  if (!selected || !owner_web_contents_) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  auto* context = owner_web_contents_->GetBrowserContext();
  auto* service = AIChatServiceFactory::GetForBrowserContext(context);
  auto* conversation =
      service ? service->GetConversation(conversation_uuid) : nullptr;
  if (!conversation) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  // A workspace's workspace:// URL isn't in |kAllowedContentSchemes|, so attach
  // it directly via the manager rather than
  // AIChatService::AssociateOwnedContent (which would reject the scheme).
  conversation->associated_content_manager()->AddOwnedContent(
      std::make_unique<ai_chat::WorkspaceAssociatedContent>(
          *selected, context,
          base::BindOnce(&brave::AttachPrivacySensitiveTabHelpers)));
  std::move(callback).Run(selected->AsUTF8Unsafe());
}

void AIChatUIPageHandler::OpenWorkspaceFile(const GURL& workspace_url,
                                            const std::string& file_path) {
  if (!base::FeatureList::IsEnabled(features::kAIChatWorkspaceTools)) {
    return;
  }
  std::optional<GURL> file_url =
      ai_chat::WorkspaceAssociatedContent::GetFileUrl(workspace_url, file_path);
  if (!file_url) {
    return;
  }

  // From the side panel, the current tab is the one the panel is alongside.
  if (active_chat_tab_helper_) {
    active_chat_tab_helper_->GetWebContents().OpenURL(
        {*file_url, content::Referrer(),
         ui::mojom::WindowOpenDisposition::kCurrentTab,
         ui::PAGE_TRANSITION_LINK, false},
        /*navigation_handle_callback=*/{});
    return;
  }

  // AI Chat is itself the current tab, so don't navigate it away from the
  // conversation. Move the conversation into the side panel (when supported)
  // and open the file in a tab in its place, as for other links.
  ai_chat::MaybeMoveFullPageChatToSidePanel(owner_web_contents_);
  OpenURLInNewTab(*file_url);
}

void AIChatUIPageHandler::OpenAIChatSettings() {
#if !BUILDFLAG(IS_ANDROID)
  const GURL url(kAIChatSettingsURL);
  ShowSingletonTab(profile_, url);
#else
  ai_chat::ShowBraveLeoSettings(owner_web_contents_.get());
#endif
}

void AIChatUIPageHandler::OpenMemorySettings() {
#if !BUILDFLAG(IS_ANDROID)
  chrome::ShowSettingsSubPageForProfile(
      profile_, ai_chat::kBraveAIChatCustomizationSubPage);
#else
  NOTIMPLEMENTED();
#endif
}

void AIChatUIPageHandler::OpenConversationFullPage(
    const std::string& conversation_uuid) {
  CHECK(ai_chat::features::IsAIChatHistoryEnabled());
#if !BUILDFLAG(IS_ANDROID)
  if (ai_chat_metrics_) {
    ai_chat_metrics_->RecordFullPageSwitch();
  }

  // If this conversation is the live AI Chat hosted in the (global) side panel,
  // move that live `WebContents` into a full-page tab, preserving its state,
  // instead of navigating a fresh one. No-op unless the feature is enabled and
  // the side panel is the standalone global AI Chat; otherwise fall through to
  // the fresh full-page tab navigation.
  if (ai_chat::MaybeMoveSidePanelChatToTab(owner_web_contents_)) {
    return;
  }

  NavigateParams params(profile_, ConversationUrl(conversation_uuid),
                        ui::PAGE_TRANSITION_TYPED);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.referrer = content::Referrer();
  Navigate(&params);

  // The conversation is now shown in a full-page tab, so close the AI Chat side
  // panel if it's the one currently open to avoid showing the same conversation
  // in two places.
  ai_chat::ClosePanelIfChatActive(owner_web_contents_);
#endif
}

void AIChatUIPageHandler::OpenAIChatAgentProfile() {
  CHECK(ai_chat::features::IsAIChatAgentProfileEnabled());
#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
  ai_chat::OpenBrowserWindowForAIChatAgentProfile(*profile_);
#endif
}

void AIChatUIPageHandler::OpenURL(const GURL& url) {
  if (!url.SchemeIs(content::kChromeUIScheme) &&
      !url.SchemeIs(url::kHttpsScheme)) {
    return;
  }

  // A link in the AI Chat UI was clicked. If AI Chat is a full browser tab,
  // move the live conversation into the side panel and open the link in a tab
  // in its place. No-op unless the feature is enabled and AI Chat is a full
  // tab. Neither the links AI Chat opens itself (`GoPremium` and friends, which
  // use OpenURLInNewTab directly) nor the anchors a conversation renders (which
  // the browser opens, and `AIChatFullPageLinkObserver` moves for) reach here.
  ai_chat::MaybeMoveFullPageChatToSidePanel(owner_web_contents_);

  OpenURLInNewTab(url);
}

void AIChatUIPageHandler::OpenURLInNewTab(const GURL& url) {
#if BUILDFLAG(IS_ANDROID)
  owner_web_contents_->OpenURL(
      {url, content::Referrer(),
       ui::mojom::WindowOpenDisposition::kNewForegroundTab,
       ui::PAGE_TRANSITION_LINK, false},
      /*navigation_handle_callback=*/{});
#else
  NavigateParams params(profile_, url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.referrer = content::Referrer();
  Navigate(&params);
#endif  // !BUILDFLAG(IS_ANDROID)
}

void AIChatUIPageHandler::OpenStorageSupportUrl() {
  OpenURLInNewTab(GURL(kLeoStorageSupportUrl));
}

void AIChatUIPageHandler::GoPremium() {
#if !BUILDFLAG(IS_ANDROID)
  OpenURLInNewTab(GURL(kLeoGoPremiumUrl));
#else
  ai_chat::GoPremium(owner_web_contents_.get());
#endif
}

void AIChatUIPageHandler::RefreshPremiumSession() {
  OpenURLInNewTab(GURL(kLeoRefreshPremiumSessionUrl));
}

void AIChatUIPageHandler::ManagePremium() {
#if !BUILDFLAG(IS_ANDROID)
  OpenURLInNewTab(GURL(kURLManagePremium));
#else
  if (!owner_web_contents_) {
    return;
  }
  Profile* profile =
      Profile::FromBrowserContext(owner_web_contents_->GetBrowserContext());
  if (profile->GetPrefs()->GetBoolean(
          ai_chat::prefs::kBraveChatSubscriptionActiveAndroid)) {
    // The subscription was bought through Google Play, so it's managed there.
    platform_util::OpenExternal(GURL(kURLManagePlaySubscription));
    return;
  }
  // AI Chat runs in a Custom Tab, so open the account page in the tabbed
  // browser and bring that to the front. Navigate() creates a browser window
  // if there isn't one, which it only does asynchronously on Android.
  auto params = std::make_unique<NavigateParams>(
      profile, GURL(kURLManagePremium), ui::PAGE_TRANSITION_LINK);
  params->disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  NavigateParams* params_ptr = params.get();
  Navigate(params_ptr, base::BindOnce(
                           [](std::unique_ptr<NavigateParams> params,
                              base::WeakPtr<content::NavigationHandle> handle) {
                             if (!handle) {
                               return;
                             }
                             tabs::TabInterface* tab =
                                 tabs::TabInterface::MaybeGetFromContents(
                                     handle->GetWebContents());
                             BrowserWindowInterface* browser =
                                 tab ? tab->GetBrowserWindowInterface()
                                     : nullptr;
                             if (browser) {
                               browser->GetWindow()->Activate();
                             }
                           },
                           std::move(params)));
#endif
}

void AIChatUIPageHandler::OpenModelSupportUrl() {
  OpenURLInNewTab(GURL(kLeoModelSupportUrl));
}

void AIChatUIPageHandler::ChatContextObserver::WebContentsDestroyed() {
  page_handler_->HandleWebContentsDestroyed();
}

void AIChatUIPageHandler::HandleWebContentsDestroyed() {
  active_chat_tab_helper_ = nullptr;
  associated_content_delegate_observation_.Reset();
  chat_context_observer_.reset();
}

#if !BUILDFLAG(IS_ANDROID)
void AIChatUIPageHandler::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (!selection.active_tab_changed() ||
      !features::IsAIChatGlobalSidePanelEverywhereEnabled()) {
    return;
  }

  // Unobserve the old tab.
  associated_content_delegate_observation_.Reset();
  chat_context_observer_.reset();
  active_chat_tab_helper_ = nullptr;

  auto* new_contents = selection.new_contents.get();
  if (new_contents) {
    auto* active_chat_tab_helper = ai_chat::AIChatTabHelper::From(
        tabs::TabInterface::MaybeGetFromContents(new_contents));
    if (active_chat_tab_helper) {
      active_chat_tab_helper_ = active_chat_tab_helper;
      associated_content_delegate_observation_.Observe(
          &active_chat_tab_helper_->web_contents_content());
      chat_context_observer_ =
          std::make_unique<ChatContextObserver>(new_contents, *this);
    }
  }

  // Always notify the frontend of the new default tab content ID so that the
  // attachments menu knows which tab is current (defaultTabContentId).
  if (!chat_ui_.is_bound()) {
    return;
  }
  NotifyNewDefaultConversation();
}
#endif

void AIChatUIPageHandler::OnDestroyed(AssociatedContentDelegate* delegate) {
  // The content is owned by the tab helper, which is destroyed before its
  // contents when the tab closes or its contents is replaced.
  associated_content_delegate_observation_.Reset();
  active_chat_tab_helper_ = nullptr;
}

void AIChatUIPageHandler::OnNewPage(AssociatedContentDelegate* delegate) {
  if (!features::IsAIChatGlobalSidePanelEverywhereEnabled() ||
      !active_chat_tab_helper_) {
    return;
  }
  // By the time OnNewPage fires, AssociatedContentManager::OnRequestArchive
  // has already run and set_uuid has been updated for the new page. Notify the
  // frontend so it can detach the old content and attach the new page's
  // content.
  if (!chat_ui_.is_bound()) {
    return;
  }
  NotifyNewDefaultConversation();
}

void AIChatUIPageHandler::OnRequestArchive(
    AssociatedContentDelegate* delegate) {
  if (features::IsAIChatGlobalSidePanelEverywhereEnabled()) {
    return;
  }
  // This is only applicable to content-adjacent UI, e.g. SidePanel on Desktop
  // where it would like to remain associated with the Tab and move away from
  // Conversations of previous navigations. That doens't apply to the standalone
  // UI where it will keep a previous navigation's conversation active.

  // chat_ui_ may not be bound yet if a navigation occurs before the WebUI
  // frontend calls SetChatUI().
  if (!chat_ui_.is_bound()) {
    return;
  }
  NotifyNewDefaultConversation();
}

void AIChatUIPageHandler::CloseUI() {
#if !BUILDFLAG(IS_ANDROID)
  ai_chat::ClosePanel(owner_web_contents_);
#else
  ai_chat::CloseActivity(owner_web_contents_);
#endif
}

void AIChatUIPageHandler::SetChatUI(mojo::PendingRemote<mojom::ChatUI> chat_ui,
                                    SetChatUICallback callback) {
  chat_ui_.Bind(std::move(chat_ui));
  std::move(callback).Run(
// Android is always standalone.
#if BUILDFLAG(IS_ANDROID)
      true
#else
      active_chat_tab_helper_ == nullptr
#endif
  );

  NotifyNewDefaultConversation();
}

void AIChatUIPageHandler::NotifyNewDefaultConversation() {
  chat_ui_->OnNewDefaultConversation(
      active_chat_tab_helper_ &&
              ai_chat::CanAssociateContent(
                  &active_chat_tab_helper_->web_contents_content())
          ? std::make_optional(
                active_chat_tab_helper_->web_contents_content().content_id())
          : std::nullopt);
}

void AIChatUIPageHandler::BindRelatedConversation(
    mojo::PendingReceiver<mojom::ConversationHandler> receiver,
    mojo::PendingRemote<mojom::ConversationUI> conversation_ui_handler) {
  ConversationHandler* conversation;
  if (!active_chat_tab_helper_ || !conversations_are_content_associated_) {
    conversation = AIChatServiceFactory::GetForBrowserContext(profile_)
                       ->CreateConversation();
    // For global panel, associate the current tab's content synchronously so
    // GetState() on the frontend returns it already populated. Tab switches
    // are handled by the frontend via AssociateTab/DisassociateContent.
    if (active_chat_tab_helper_) {
      conversation->associated_content_manager()->AddContent(
          &active_chat_tab_helper_->web_contents_content());
    }
  } else {
    // GetOrCreateConversationHandlerForContent ensures the side panel binds to
    // the same conversation already tied to this content_id. For example, if we
    // create a new conversation via the context menu, we want to make sure we
    // load it here.
    conversation =
        AIChatServiceFactory::GetForBrowserContext(profile_)
            ->GetOrCreateConversationHandlerForContent(
                active_chat_tab_helper_->web_contents_content().content_id(),
                active_chat_tab_helper_->web_contents_content().GetWeakPtr());
  }

  conversation->Bind(std::move(receiver), std::move(conversation_ui_handler));
}

void AIChatUIPageHandler::AssociateTab(mojom::TabDataPtr mojom_tab,
                                       const std::string& conversation_uuid) {
  auto* contents = GetWebContentsFromTabId(mojom_tab->id);
  if (!contents) {
    return;
  }

  EnsureWebContentsLoaded(
      contents, base::BindOnce(
                    [](const std::string& conversation_uuid,
                       content::WebContents* contents) {
                      auto* tab_helper = ai_chat::AIChatTabHelper::From(
                          tabs::TabInterface::MaybeGetFromContents(contents));
                      if (!tab_helper) {
                        return;
                      }

                      AIChatServiceFactory::GetForBrowserContext(
                          contents->GetBrowserContext())
                          ->MaybeAssociateContent(
                              &tab_helper->web_contents_content(),
                              conversation_uuid);
                    },
                    conversation_uuid));
}

void AIChatUIPageHandler::AssociateUrlContent(
    const GURL& url,
    const std::string& title,
    const std::string& conversation_uuid) {
  auto* context = owner_web_contents_->GetBrowserContext();
  auto* service = AIChatServiceFactory::GetForBrowserContext(context);
  auto content = std::make_unique<ai_chat::AssociatedURLContent>(
      url, base::UTF8ToUTF16(title), context,
      base::BindOnce(&brave::AttachPrivacySensitiveTabHelpers));
  service->AssociateOwnedContent(std::move(content), conversation_uuid);
}

void AIChatUIPageHandler::DisassociateContent(
    mojom::AssociatedContentPtr content,
    const std::string& conversation_uuid) {
  auto* service = AIChatServiceFactory::GetForBrowserContext(profile_);
  service->DisassociateContent(content, conversation_uuid);
}

void AIChatUIPageHandler::NewConversation(
    mojo::PendingReceiver<mojom::ConversationHandler> receiver,
    mojo::PendingRemote<mojom::ConversationUI> conversation_ui_handler,
    const std::optional<GURL>& workspace_url) {
  ConversationHandler* conversation;
  if (active_chat_tab_helper_ && conversations_are_content_associated_) {
    conversation =
        AIChatServiceFactory::GetForBrowserContext(profile_)
            ->CreateConversationHandlerForContent(
                active_chat_tab_helper_->web_contents_content().content_id(),
                active_chat_tab_helper_->web_contents_content().GetWeakPtr());
  } else {
    conversation = AIChatServiceFactory::GetForBrowserContext(profile_)
                       ->CreateConversation();
    // For global panel, associate the current tab's content synchronously so
    // GetState() on the frontend returns it already populated.
    if (active_chat_tab_helper_ &&
        ai_chat::CanAssociateContent(
            &active_chat_tab_helper_->web_contents_content())) {
      conversation->associated_content_manager()->AddContent(
          &active_chat_tab_helper_->web_contents_content());
    }
  }

  // Content uuids are unique across conversations, so the workspace gets a new
  // one.
  if (workspace_url &&
      base::FeatureList::IsEnabled(features::kAIChatWorkspaceTools)) {
    if (auto workspace = WorkspaceAssociatedContent::CreateFromUrl(
            *workspace_url, /*content_uuid=*/std::nullopt, profile_,
            base::BindOnce(&brave::AttachPrivacySensitiveTabHelpers))) {
      conversation->associated_content_manager()->AddOwnedContent(
          std::move(workspace));
    }
  }

  conversation->Bind(std::move(receiver), std::move(conversation_ui_handler));
}

void AIChatUIPageHandler::BindParentUIFrameFromChildFrame(
    mojo::PendingReceiver<mojom::ParentUIFrame> receiver) {
  if (!chat_ui_.is_bound()) {
    return;
  }
  chat_ui_->OnChildFrameBound(std::move(receiver));
}

void AIChatUIPageHandler::SetDisplayMode(bool is_standalone) {
  if (!chat_ui_.is_bound()) {
    return;
  }
  chat_ui_->OnDisplayModeChanged(is_standalone);
}

}  // namespace ai_chat

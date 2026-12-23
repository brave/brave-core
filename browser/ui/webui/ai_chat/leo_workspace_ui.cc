// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/leo_workspace_ui.h"

#include <string>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "brave/browser/ui/webui/ai_chat/leo_workspace_page_handler.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/leo_workspace_util.h"
#include "brave/components/ai_chat/resources/grit/ai_chat_ui_generated_map.h"
#include "brave/components/constants/webui_url_constants.h"
#include "build/build_config.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/file_system_access/chrome_file_system_access_permission_context.h"
#include "chrome/browser/file_system_access/file_system_access_permission_context_factory.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/grit/brave_components_resources.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/file_system_access_permission_context.h"
#include "content/public/browser/file_system_access_permission_grant.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/service_worker_context.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "pdf/buildflags.h"
#include "printing/buildflags/buildflags.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "third_party/blink/public/common/service_worker/service_worker_status_code.h"
#include "third_party/blink/public/common/storage_key/storage_key.h"
#include "third_party/blink/public/mojom/service_worker/service_worker_registration_options.mojom.h"
#include "ui/webui/webui_util.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace ai_chat {

namespace {

constexpr char kViewerServiceWorkerScript[] = "leo_workspace_view_sw.bundle.js";

std::string UntrustedOrigin(std::string_view host) {
  return base::StrCat(
      {content::kChromeUIUntrustedScheme, url::kStandardSchemeSeparator, host});
}

// Creates a data source with restrictive baseline CSPs. Callers should override
// frame-src, frame-ancestors, and worker-src as needed for their use case.
content::WebUIDataSource* CreateAndAddDataSource(
    content::BrowserContext* browser_context,
    std::string_view host,
    int default_resource_id) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      browser_context, UntrustedOrigin(host) + "/");

  webui::SetupWebUIDataSource(source, kAiChatUiGenerated, default_resource_id);

  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::DefaultSrc, "default-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ScriptSrc,
      "script-src 'self' chrome-untrusted://resources;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::StyleSrc,
      "style-src 'self' chrome-untrusted://resources;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ConnectSrc, "connect-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ObjectSrc, "object-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameSrc, "frame-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameAncestors,
      "frame-ancestors 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::WorkerSrc, "worker-src 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FormAction, "form-action 'none';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::BaseURI, "base-uri 'none';");

  return source;
}

void CreateAndAddViewerDataSource(content::BrowserContext* browser_context,
                                  const GURL& viewer_url,
                                  std::string_view workspace_host) {
  content::WebUIDataSource* source = CreateAndAddDataSource(
      browser_context, viewer_url.host(), IDR_AI_CHAT_LEO_WORKSPACE_VIEW_HTML);

  // Viewer-specific CSP overrides: allow 'unsafe-inline' styles for dynamic
  // content, allow framing itself for file display, allow being framed by
  // workspace, the AI Chat page and its conversation frame (frame-ancestors is
  // checked against every ancestor, and the workspace is framed by either),
  // and allow service worker.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::StyleSrc,
      "style-src 'self' 'unsafe-inline' chrome-untrusted://resources;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameSrc, "frame-src 'self';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameAncestors,
      absl::StrFormat("frame-ancestors %s %s %s;",
                      UntrustedOrigin(workspace_host), kAIChatUIURL,
                      kAIChatUntrustedConversationUIURL));
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::WorkerSrc, "worker-src 'self';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ImgSrc, "img-src 'self';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::MediaSrc, "media-src 'self';");
}

void CreateAndAddWorkspaceDataSource(content::BrowserContext* browser_context,
                                     const GURL& url) {
  content::WebUIDataSource* source = CreateAndAddDataSource(
      browser_context, url.host(), IDR_AI_CHAT_LEO_WORKSPACE_HTML);

  // Whether LeoWorkspaceHandler.PrintFileToPdf can print, so that the page
  // only offers html_to_pdf where it works.
  source->AddBoolean("isPrintToPdfSupported", BUILDFLAG(ENABLE_PRINTING));
  // Likewise for LeoWorkspaceHandler.ExtractPdfText and pdf_to_text.
  source->AddBoolean("isPdfTextExtractionSupported", BUILDFLAG(ENABLE_PDF));

  // Workspace-specific CSP overrides: allow inline styles and framing the
  // viewer origin.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::StyleSrc,
      "style-src 'self' 'unsafe-inline' chrome-untrusted://resources;");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameSrc,
      absl::StrFormat("frame-src %s;",
                      GetLeoWorkspaceViewerOrigin(url.host()).Serialize()));

  // Allow being framed by the AI Chat page for the workspace file lightbox, and
  // by its conversation frame for `::workspace[path]{inline}` directives.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameAncestors,
      absl::StrFormat("frame-ancestors %s %s;", kAIChatUIURL,
                      kAIChatUntrustedConversationUIURL));
}

// Registers the service worker from the browser since chrome-untrusted://
// origins cannot call navigator.serviceWorker.register().
void RegisterViewerServiceWorker(content::BrowserContext* browser_context,
                                 const GURL& viewer_url) {
  content::ServiceWorkerContext* service_worker_context =
      browser_context->GetStoragePartitionForUrl(viewer_url)
          ->GetServiceWorkerContext();
  if (!service_worker_context) {
    return;
  }

  const blink::StorageKey storage_key =
      blink::StorageKey::CreateFirstParty(url::Origin::Create(viewer_url));

  blink::mojom::ServiceWorkerRegistrationOptions options(
      viewer_url, blink::mojom::ScriptType::kModule,
      blink::mojom::ServiceWorkerUpdateViaCache::kNone);
  service_worker_context->RegisterServiceWorker(
      viewer_url.Resolve(kViewerServiceWorkerScript), storage_key, options,
      content::GlobalRenderFrameHostId(),
      base::BindOnce(
          [](const GURL& viewer_url, blink::ServiceWorkerStatusCode status) {
            if (status != blink::ServiceWorkerStatusCode::kOk) {
              LOG(ERROR) << "Leo workspace viewer service worker registration "
                            "failed for "
                         << viewer_url << ": "
                         << blink::ServiceWorkerStatusToString(status);
            }
          },
          viewer_url));
}

}  // namespace

url::Origin GetLeoWorkspaceViewerOrigin(std::string_view workspace_host) {
  return url::Origin::Create(GURL(UntrustedOrigin(
      base::StrCat({kAIChatLeoWorkspaceViewUIHostPrefix, workspace_host}))));
}

bool LeoWorkspaceUIConfig::IsWebUIEnabled(
    content::BrowserContext* browser_context) {
  return base::FeatureList::IsEnabled(features::kAIChatWorkspaceTools) &&
         IsAIChatEnabled(user_prefs::UserPrefs::Get(browser_context));
}

bool LeoWorkspaceUIConfig::ShouldHandleSubdomains() const {
  return true;
}

bool LeoWorkspaceUIConfig::ShouldHandleURL(const GURL& url) {
  return IsAIChatLeoWorkspaceHost(url.host()) ||
         IsAIChatLeoWorkspaceViewHost(url.host());
}

std::unique_ptr<content::WebUIController>
LeoWorkspaceUIConfig::CreateWebUIController(content::WebUI* web_ui,
                                            const GURL& url) {
  if (IsAIChatLeoWorkspaceViewHost(url.host())) {
    return std::make_unique<LeoWorkspaceViewUI>(web_ui, url);
  }
  return std::make_unique<LeoWorkspaceUI>(web_ui, url);
}

LeoWorkspaceUIConfig::LeoWorkspaceUIConfig()
    : WebUIConfig(content::kChromeUIUntrustedScheme,
                  kAIChatLeoWorkspaceUIHost) {}

LeoWorkspaceUIConfig::~LeoWorkspaceUIConfig() = default;

void LeoWorkspaceUIConfig::RegisterURLDataSource(
    content::BrowserContext* browser_context) {}

bool LeoWorkspaceUIConfig::ShouldInterceptNavigationsWithServiceWorker() {
  return true;
}

LeoWorkspaceUI::LeoWorkspaceUI(content::WebUI* web_ui, const GURL& url)
    : ui::UntrustedWebUIController(web_ui) {
  CHECK(IsAIChatLeoWorkspaceHost(url.host()));
  content::BrowserContext* browser_context =
      web_ui->GetWebContents()->GetBrowserContext();
  CreateAndAddWorkspaceDataSource(browser_context, url);
#if !BUILDFLAG(IS_ANDROID)
  // Android has neither persisted grants nor their setting.
  ActivatePersistedFolderAccess(url::Origin::Create(url));
#endif
}

LeoWorkspaceUI::~LeoWorkspaceUI() = default;

void LeoWorkspaceUI::BindInterface(
    mojo::PendingReceiver<mojom::LeoWorkspaceHandler> receiver) {
  page_handler_ =
      std::make_unique<LeoWorkspacePageHandler>(web_ui(), std::move(receiver));
}

void LeoWorkspaceUI::ActivatePersistedFolderAccess(const url::Origin& origin) {
  content::BrowserContext* browser_context =
      web_ui()->GetWebContents()->GetBrowserContext();
  // Reset by "Remove access". BLOCK keeps the access for this session.
  if (HostContentSettingsMapFactory::GetForProfile(browser_context)
          ->GetContentSetting(
              origin.GetURL(), origin.GetURL(),
              ContentSettingsType::FILE_SYSTEM_ACCESS_EXTENDED_PERMISSION) ==
      CONTENT_SETTING_ASK) {
    return;
  }

  using PermissionContext = content::FileSystemAccessPermissionContext;
  auto* permission_context =
      FileSystemAccessPermissionContextFactory::GetForProfile(browser_context);
  // Holding a grant that is still active would keep it from a site-wide block.
  if (!permission_context->CanObtainReadPermission(origin)) {
    return;
  }
  // Empty if editing is blocked.
  const auto persisted = permission_context->ConvertObjectsToGrants(
      permission_context->GetGrantedObjects(origin));

  for (const content::PathInfo& folder : persisted.directory_read_grants) {
    folder_grants_.push_back(permission_context->GetReadPermissionGrant(
        origin, folder, PermissionContext::HandleType::kDirectory,
        PermissionContext::AccessTrigger::kDragAndDrop));
  }
  for (const content::PathInfo& folder : persisted.directory_write_grants) {
    folder_grants_.push_back(permission_context->GetWritePermissionGrant(
        origin, folder, PermissionContext::HandleType::kDirectory,
        PermissionContext::AccessTrigger::kSave));
  }
}

WEB_UI_CONTROLLER_TYPE_IMPL(LeoWorkspaceUI)

LeoWorkspaceViewUI::LeoWorkspaceViewUI(content::WebUI* web_ui, const GURL& url)
    : ui::UntrustedWebUIController(web_ui) {
  CHECK(IsAIChatLeoWorkspaceViewHost(url.host()));
  content::BrowserContext* browser_context =
      web_ui->GetWebContents()->GetBrowserContext();
  const GURL viewer_url(UntrustedOrigin(url.host()) + "/");
  const std::string_view workspace_host = url.host().substr(
      std::string_view(kAIChatLeoWorkspaceViewUIHostPrefix).size());
  CreateAndAddViewerDataSource(browser_context, viewer_url, workspace_host);
  RegisterViewerServiceWorker(browser_context, viewer_url);
}

LeoWorkspaceViewUI::~LeoWorkspaceViewUI() = default;

}  // namespace ai_chat

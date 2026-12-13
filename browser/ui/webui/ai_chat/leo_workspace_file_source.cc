// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/leo_workspace_file_source.h"

#include <optional>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/types/optional_util.h"
#include "brave/browser/ui/webui/ai_chat/leo_workspace_opfs_reader.h"
#include "brave/components/ai_chat/content/browser/workspace_associated_content.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/leo_workspace_util.h"
#include "brave/components/constants/webui_url_constants.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "net/base/mime_util.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace ai_chat {

namespace {

// The workspace file path |url| asks for. The page escapes each segment
// (workspaceFileUrl()), as Blink does for a file's relative URLs. Fails for an
// escaped '/' or '\', which no file name holds, and escaped control
// characters.
std::optional<std::string> GetFilePath(const GURL& url) {
  std::string_view escaped = url.path();
  if (!escaped.starts_with('/')) {
    return std::nullopt;
  }
  std::string path;
  if (!base::UnescapeBinaryURLComponentSafe(escaped.substr(1),
                                            /*fail_on_path_separators=*/true,
                                            &path)) {
    return std::nullopt;
  }
  return path;
}

// No bytes fails the request with a network error.
void OnFileRead(content::URLDataSource::GotDataCallback callback,
                WorkspaceFileReadResult result) {
  std::move(callback).Run(std::move(result).value_or(nullptr));
}

// <uuid>, from |viewer_host|, view.<uuid>.leo-workspace.
std::string_view GetWorkspaceId(std::string_view viewer_host) {
  CHECK(IsAIChatLeoWorkspaceViewHost(viewer_host));
  viewer_host.remove_prefix(
      std::string_view(kAIChatLeoWorkspaceViewUIHostPrefix).size());
  viewer_host.remove_suffix(
      std::string_view(kAIChatLeoWorkspaceUIHostSuffix).size());
  return viewer_host;
}

// The file |url| asks for in the workspace |workspace_id|, if there is one to
// read.
std::optional<WorkspaceOpfsFile> ResolveFile(
    std::string_view workspace_id,
    const GURL& url,
    const content::WebContents::Getter& wc_getter) {
  // Only a service worker requests without a frame, and this origin has none.
  content::WebContents* web_contents = wc_getter.Run();
  if (!web_contents) {
    return std::nullopt;
  }
  std::optional<std::string> path = GetFilePath(url);
  if (!path) {
    return std::nullopt;
  }
  return base::OptionalFromExpected(ResolveWorkspaceOpfsFile(
      web_contents->GetBrowserContext(), workspace_id, *path));
}

}  // namespace

LeoWorkspaceFileSource::LeoWorkspaceFileSource(std::string_view viewer_host)
    : viewer_host_(viewer_host),
      workspace_id_(GetWorkspaceId(viewer_host)),
      workspace_origin_(
          url::Origin::Create(
              WorkspaceAssociatedContent::BuildPageUrl(workspace_id_))
              .Serialize()) {}

LeoWorkspaceFileSource::~LeoWorkspaceFileSource() = default;

std::string LeoWorkspaceFileSource::GetSource() {
  return base::StrCat({content::kChromeUIUntrustedScheme,
                       url::kStandardSchemeSeparator, viewer_host_, "/"});
}

void LeoWorkspaceFileSource::StartDataRequest(
    const GURL& url,
    const content::WebContents::Getter& wc_getter,
    GotDataCallback callback) {
  std::optional<WorkspaceOpfsFile> file =
      ResolveFile(workspace_id_, url, wc_getter);
  if (!file) {
    std::move(callback).Run(nullptr);
    return;
  }
  ReadOpfsFile(std::move(*file), kMaxFileSize,
               base::BindOnce(&OnFileRead, std::move(callback)));
}

std::string LeoWorkspaceFileSource::GetMimeType(const GURL& url) {
  // The type the workspace page's File objects for OPFS files have. It must
  // depend on the URL alone, as it's asked for before the file is read.
  std::optional<std::string> path = GetFilePath(url);
  std::optional<std::vector<base::FilePath>> segments =
      path ? ParseWorkspaceFilePath(*path) : std::nullopt;
  std::string mime_type;
  if (segments &&
      net::GetWellKnownMimeTypeFromFile(segments->back(), &mime_type)) {
    return mime_type;
  }
  return "application/octet-stream";
}

bool LeoWorkspaceFileSource::AllowCaching() {
  return false;
}

bool LeoWorkspaceFileSource::ShouldServeMimeTypeAsContentTypeHeader() {
  return true;
}

bool LeoWorkspaceFileSource::ShouldServiceRequest(
    const GURL& url,
    content::BrowserContext* browser_context,
    int render_process_id) {
  return url.SchemeIs(content::kChromeUIUntrustedScheme) &&
         url.host() == viewer_host_;
}

// Each value is a whole directive, as they are joined without a separator.
std::string LeoWorkspaceFileSource::GetContentSecurityPolicy(
    network::mojom::CSPDirectiveName directive) {
  using network::mojom::CSPDirectiveName;
  switch (directive) {
    case CSPDirectiveName::DefaultSrc:
      // There is no directive slot for `sandbox`, so it rides on this one.
      // Without allow-popups, allow-forms, allow-modals, allow-downloads or
      // allow-top-navigation, a file can't open, submit, prompt, download or
      // navigate anything outside its frame.
      return "default-src 'none'; sandbox allow-scripts allow-same-origin;";
    case CSPDirectiveName::ScriptSrc:
      return "script-src 'self' 'unsafe-inline';";
    case CSPDirectiveName::StyleSrc:
      return "style-src 'self' 'unsafe-inline';";
    case CSPDirectiveName::ImgSrc:
      return "img-src 'self' data: blob:;";
    case CSPDirectiveName::MediaSrc:
      return "media-src 'self' data: blob:;";
    case CSPDirectiveName::FontSrc:
      return "font-src 'self' data:;";
    case CSPDirectiveName::ConnectSrc:
      return "connect-src 'none';";
    case CSPDirectiveName::FrameSrc:
      return "frame-src 'none';";
    case CSPDirectiveName::WorkerSrc:
      return "worker-src 'none';";
    case CSPDirectiveName::ObjectSrc:
      return "object-src 'none';";
    case CSPDirectiveName::ChildSrc:
      return "child-src 'none';";
    case CSPDirectiveName::FormAction:
      return "form-action 'none';";
    case CSPDirectiveName::BaseURI:
      return "base-uri 'none';";
    case CSPDirectiveName::FrameAncestors:
      // Checked against every ancestor: the workspace, which the AI Chat page
      // frames for its lightbox, and its conversation frame for an inline
      // file.
      return base::StrCat({"frame-ancestors ", workspace_origin_, " ",
                           kAIChatUIURL, " ", kAIChatUntrustedConversationUIURL,
                           ";"});
    case CSPDirectiveName::RequireTrustedTypesFor:
    case CSPDirectiveName::TrustedTypes:
      // Files are written by the model, not to Trusted Types.
      return std::string();
    default:
      // fenced-frame-src falls back to frame-src.
      return content::URLDataSource::GetContentSecurityPolicy(directive);
  }
}

}  // namespace ai_chat

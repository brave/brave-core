// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_WEBUI_AI_CHAT_LEO_WORKSPACE_FILE_SOURCE_H_
#define BRAVE_BROWSER_UI_WEBUI_AI_CHAT_LEO_WORKSPACE_FILE_SOURCE_H_

#include <cstdint>
#include <string>
#include <string_view>

#include "content/public/browser/url_data_source.h"

namespace ai_chat {

// Serves the files of a workspace's origin private file system (OPFS) from
// its viewer origin, chrome-untrusted://view.<uuid>.leo-workspace/<path>, so
// that a workspace can display a file in a frame, with the file's relative
// URLs resolving to its sibling files. The file is read by the browser, so
// the viewer origin is given no access to the workspace's storage, and the
// workspace page's script isn't involved. It is served with a CSP that runs
// it in a sandbox, lets it load only its own origin's resources and connect
// nowhere, and lets only the workspace and AI Chat frame it.
//
// A file that can't be read, including any file of a workspace with a
// user-picked folder, fails to load with a network error.
//
// It doesn't turn on SupportsRangeRequests(). Blink media takes a
// chrome-untrusted resource's length from a response's Content-Length plus
// the offset it asked from, and the range path that turns on sends the whole
// file's size as the Content-Length, so a seek would fail. Without it, the
// loader slices the whole file to any Range and sends the slice's size, which
// adds up to the file's.
class LeoWorkspaceFileSource : public content::URLDataSource {
 public:
  // The largest file served. Each request, a media seek included, holds the
  // whole file in memory.
  static constexpr int64_t kMaxFileSize = 256 * 1024 * 1024;

  // |viewer_host| is view.<uuid>.leo-workspace.
  explicit LeoWorkspaceFileSource(std::string_view viewer_host);
  ~LeoWorkspaceFileSource() override;

  LeoWorkspaceFileSource(const LeoWorkspaceFileSource&) = delete;
  LeoWorkspaceFileSource& operator=(const LeoWorkspaceFileSource&) = delete;

  // content::URLDataSource:
  std::string GetSource() override;
  void StartDataRequest(const GURL& url,
                        const content::WebContents::Getter& wc_getter,
                        GotDataCallback callback) override;
  std::string GetMimeType(const GURL& url) override;
  bool AllowCaching() override;
  bool ShouldServeMimeTypeAsContentTypeHeader() override;
  bool ShouldServiceRequest(const GURL& url,
                            content::BrowserContext* browser_context,
                            int render_process_id) override;
  std::string GetContentSecurityPolicy(
      network::mojom::CSPDirectiveName directive) override;

 private:
  // view.<uuid>.leo-workspace.
  const std::string viewer_host_;
  // <uuid>.
  const std::string workspace_id_;
  // chrome-untrusted://<uuid>.leo-workspace.
  const std::string workspace_origin_;
};

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_UI_WEBUI_AI_CHAT_LEO_WORKSPACE_FILE_SOURCE_H_

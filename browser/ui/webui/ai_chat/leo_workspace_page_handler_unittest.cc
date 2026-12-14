// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/leo_workspace_page_handler.h"

#include <string>
#include <string_view>

#include "base/memory/scoped_refptr.h"
#include "base/strings/strcat.h"
#include "base/test/test_future.h"
#include "base/types/expected.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/mojom/leo_workspace.mojom.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "content/public/test/test_web_ui.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/base/net_errors.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace ai_chat {

namespace {

constexpr char kWorkspaceId[] = "abc";

// chrome-untrusted://<host>|path|.
GURL UntrustedURL(std::string_view host, std::string_view path) {
  return GURL(base::StrCat({content::kChromeUIUntrustedScheme,
                            url::kStandardSchemeSeparator, host, path}));
}

// The workspace |id|'s page, chrome-untrusted://<id>.leo-workspace|path|.
GURL WorkspaceURL(std::string_view id, std::string_view path = "/") {
  return UntrustedURL(base::StrCat({id, kAIChatLeoWorkspaceUIHostSuffix}),
                      path);
}

// The URL the workspace |id|'s file at |path| is served from,
// chrome-untrusted://view.<id>.leo-workspace|path|.
GURL ViewerURL(std::string_view id, std::string_view path = "/") {
  return UntrustedURL(base::StrCat({kAIChatLeoWorkspaceViewUIHostPrefix, id,
                                    kAIChatLeoWorkspaceUIHostSuffix}),
                      path);
}

}  // namespace

class LeoWorkspacePageHandlerTest : public ChromeRenderViewHostTestHarness {
 protected:
  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    NavigateAndCommit(WorkspaceURL(kWorkspaceId));
  }

  content::RenderFrameHost* workspace() { return main_rfh(); }

  // Appends a child named |name| to |parent| and navigates it to |url|.
  static content::RenderFrameHost* AppendFrame(content::RenderFrameHost* parent,
                                               std::string_view name,
                                               const GURL& url) {
    content::RenderFrameHost* child =
        content::RenderFrameHostTester::For(parent)->AppendChild(
            std::string(name));
    return content::NavigationSimulator::NavigateAndCommitFromDocument(url,
                                                                       child);
  }

  // Frames the workspace's |file|, as a frame named |name|. Returns the file's
  // frame.
  content::RenderFrameHost* DisplayFile(std::string_view name,
                                        std::string_view file) {
    return AppendFrame(workspace(), name,
                       ViewerURL(kWorkspaceId, base::StrCat({"/", file})));
  }

  // Asks the handler for the workspace to print the file in the frame
  // |file_frame_name|.
  base::expected<mojo_base::BigBuffer, std::string> PrintFileToPdf(
      std::string_view file_frame_name) {
    content::TestWebUI web_ui;
    web_ui.set_web_contents(web_contents());
    web_ui.set_render_frame_host(workspace());
    mojo::Remote<mojom::LeoWorkspaceHandler> remote;
    LeoWorkspacePageHandler handler(&web_ui,
                                    remote.BindNewPipeAndPassReceiver());
    base::test::TestFuture<base::expected<mojo_base::BigBuffer, std::string>>
        printed;
    handler.PrintFileToPdf(std::string(file_frame_name), /*landscape=*/false,
                           printed.GetCallback());
    return printed.Take();
  }
};

TEST_F(LeoWorkspacePageHandlerTest, FindsTheNamedFileFrame) {
  DisplayFile("first", "a.txt");
  content::RenderFrameHost* file = DisplayFile("second", "docs/b.txt");
  EXPECT_EQ(ViewerURL(kWorkspaceId, "/docs/b.txt"),
            file->GetLastCommittedURL());
  EXPECT_EQ(file, FindLeoWorkspaceFileFrame(workspace(), "second"));
}

TEST_F(LeoWorkspacePageHandlerTest, FindsNothingForAnotherName) {
  DisplayFile("file", "a.txt");
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace(), "other"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace(), ""));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(nullptr, "file"));
}

// Only the workspace's own document can print its files.
TEST_F(LeoWorkspacePageHandlerTest, FindsNothingFromOtherThanTheWorkspace) {
  content::RenderFrameHost* file = DisplayFile("file", "a.txt");
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(file, "file"));

  // A page that isn't a workspace, framing a workspace's file, or a page on
  // its own `view.` sibling.
  content::RenderFrameHost* page =
      AppendFrame(workspace(), "page", UntrustedURL("example", "/"));
  AppendFrame(page, "file", ViewerURL(kWorkspaceId, "/a.txt"));
  AppendFrame(page, "sibling", UntrustedURL("view.example", "/a.txt"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(page, "file"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(page, "sibling"));
}

// A frame the workspace named which isn't one of its files is never printed
// from.
TEST_F(LeoWorkspacePageHandlerTest, FindsNothingInAFrameThatIsNotAFile) {
  // Another workspace's file.
  AppendFrame(workspace(), "other", ViewerURL("def", "/a.txt"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace(), "other"));

  // A frame on the workspace's own origin.
  AppendFrame(workspace(), "self", WorkspaceURL(kWorkspaceId, "/a.txt"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace(), "self"));

  // A frame on another origin.
  AppendFrame(workspace(), "example", UntrustedURL("example", "/a.txt"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace(), "example"));

  // The root of the files' origin, which serves nothing.
  AppendFrame(workspace(), "root", ViewerURL(kWorkspaceId));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace(), "root"));

  // A frame that hasn't loaded anything.
  content::RenderFrameHostTester::For(workspace())->AppendChild("blank");
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace(), "blank"));

  // The workspace's file, but nested inside another frame rather than framed
  // by the workspace itself.
  content::RenderFrameHost* outer =
      AppendFrame(workspace(), "outer", UntrustedURL("example", "/"));
  AppendFrame(outer, "nested", ViewerURL(kWorkspaceId, "/a.txt"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace(), "nested"));
}

TEST_F(LeoWorkspacePageHandlerTest, PrintsNothingForAFrameNotDisplayed) {
  DisplayFile("file", "a.txt");
  EXPECT_EQ(base::unexpected("The file to print is not being displayed"),
            PrintFileToPdf("other"));
}

// A file that can't be read fails to load, leaving an error page in its frame,
// which isn't printed as if it were the file.
TEST_F(LeoWorkspacePageHandlerTest, PrintsNothingForAFileThatFailedToLoad) {
  content::RenderFrameHost* child =
      content::RenderFrameHostTester::For(workspace())->AppendChild("file");
  content::RenderFrameHost* file =
      content::NavigationSimulator::NavigateAndFailFromDocument(
          ViewerURL(kWorkspaceId, "/missing.html"), net::ERR_FAILED, child);
  ASSERT_TRUE(file->IsErrorDocument());
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace(), "file"));
  EXPECT_EQ(base::unexpected("The file to print could not be loaded"),
            PrintFileToPdf("file"));
}

}  // namespace ai_chat

// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/command_line.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/strings/string_view_util.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "brave/browser/ai_chat/workspace_associated_content_browsertest_base.h"
#include "brave/browser/ui/webui/ai_chat/leo_workspace_page_handler.h"
#include "brave/browser/ui/webui/ai_chat/leo_workspace_ui.h"
#include "brave/components/ai_chat/content/browser/workspace_associated_content.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/leo_workspace.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/common/content_switches.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/permissions_test_utils.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "pdf/buildflags.h"
#include "printing/buildflags/buildflags.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/features.h"
#include "third_party/blink/public/common/permissions/permission_utils.h"
#include "third_party/blink/public/mojom/permissions/permission_status.mojom.h"
#include "url/gurl.h"

namespace ai_chat {

// Workspace tests that also run on Android. They use the kind of workspace
// Android has, one backed by its origin private file system (OPFS) rather than
// a folder the user picked, and fill it through the workspace's own tools.
class WorkspaceAssociatedContentPlatformBrowserTest
    : public WorkspaceAssociatedContentBrowserTestBase {
 public:
  WorkspaceAssociatedContentPlatformBrowserTest()
      : WorkspaceAssociatedContentBrowserTestBase(/*enable_web_mcp=*/true) {
    // WebRTC otherwise hides local IPs behind mDNS host names, which not every
    // test machine can resolve, leaving ICE to time out rather than connect.
    scoped_feature_list_.InitAndDisableFeature(
        blink::features::kWebRtcHideLocalIpsWithMdns);
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    WorkspaceAssociatedContentBrowserTestBase::SetUpCommandLine(command_line);
    // Lets WebRTC connect over loopback, on test machines that have nothing
    // else.
    command_line->AppendSwitch(switches::kAllowLoopbackInPeerConnection);
  }

 protected:
  // Creates an OPFS-backed workspace and waits for its page to attach its
  // tools.
  WorkspaceAssociatedContent* CreateOpfsWorkspace() {
    WorkspaceAssociatedContent* content = CreateContent(std::nullopt);
    EXPECT_TRUE(
        base::test::RunUntil([&] { return content->tools_attached(); }));
    return content;
  }

  // Runs |content|'s tool |name| on |input| and returns its text output.
  static std::string RunTool(WorkspaceAssociatedContent* content,
                             std::string_view name,
                             const base::DictValue& input) {
    base::test::TestFuture<std::vector<std::unique_ptr<Tool>>> tools;
    content->GetContentTools(tools.GetCallback());
    for (const auto& tool : tools.Get()) {
      if (tool->Name() != name) {
        continue;
      }
      base::test::TestFuture<Tool::ToolResult, Tool::ToolArtifacts> result;
      tool->UseTool(*base::WriteJson(input), result.GetCallback());
      const Tool::ToolResult& output = result.Get<0>();
      if (output.size() != 1u || !output[0]->is_text_content_block()) {
        ADD_FAILURE() << name << " returned no text";
        return std::string();
      }
      return output[0]->get_text_content_block()->text;
    }
    ADD_FAILURE() << "no tool named " << name;
    return std::string();
  }

  // Writes |text| to the workspace file |path|. This is also what makes an
  // OPFS-backed workspace adopt its OPFS as its folder, which it otherwise only
  // does once one of its tools needs a folder.
  static void CreateFile(WorkspaceAssociatedContent* content,
                         std::string_view path,
                         std::string_view text) {
    EXPECT_THAT(RunTool(content, "str_replace_based_edit_tool",
                        base::DictValue()
                            .Set("command", "create")
                            .Set("path", path)
                            .Set("file_text", text)),
                ::testing::StartsWith(base::StrCat({"Created ", path})));
  }

  // Frames the viewer of |web_contents|' workspace, as a frame named |name|,
  // displaying |file|, and waits for the viewer to report that it has, with
  // |expected_message|: FILE_DISPLAYED, or FILE_DISPLAY_FAILED for a file it
  // couldn't display.
  static void DisplayFile(content::WebContents* web_contents,
                          const GURL& workspace_url,
                          std::string_view name,
                          std::string_view file,
                          std::string_view expected_message = "FILE_DISPLAYED",
                          base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    EXPECT_EQ(expected_message,
              content::EvalJs(web_contents,
                              content::JsReplace(
                                  R"JS(
        new Promise(resolve => {
          addEventListener('message', event => {
            if (event.data?.file === $3 &&
                (event.data.type === 'FILE_DISPLAYED' ||
                 event.data.type === 'FILE_DISPLAY_FAILED')) {
              resolve(event.data.type);
            }
          });
          const frame = document.createElement('iframe');
          frame.name = $1;
          frame.src = $2;
          document.body.appendChild(frame);
        })
    )JS",
                                  name,
                                  ViewerURL(workspace_url)
                                      .Resolve(base::StrCat({"/#file=", file})),
                                  file)));
  }

  // The page size of the first page of |pdf|, in points, as "0 0 <w> <h>".
  static std::string PdfMediaBox(std::string_view pdf) {
    static constexpr std::string_view kMediaBox = "/MediaBox [";
    const size_t media_box = pdf.find(kMediaBox);
    if (media_box == std::string_view::npos) {
      return std::string();
    }
    const size_t start = media_box + kMediaBox.size();
    return std::string(pdf.substr(start, pdf.find(']', start) - start));
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// The viewer serves a file from the path of its URL, so a file name containing
// characters that are special in a URL has to be escaped on the way in, and
// unescaped by the service worker, to reach the right file. Unescaped, the `#`
// here would cut the name short, and the service worker would look for
// "a%20b".
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentPlatformBrowserTest,
                       ViewerDisplaysFileWhoseNameNeedsEscaping) {
  auto* content = CreateOpfsWorkspace();
  CreateFile(content, "a b#1.txt", "escaped");
  content::WebContents* web_contents = content->GetWebContentsForTesting();

  const GURL viewer_url = ViewerURL(content->page_url());
  ASSERT_TRUE(
      FrameLoads(web_contents, viewer_url.Resolve("/#file=a%20b%231.txt")));
  content::RenderFrameHost* viewer =
      content::ChildFrameAt(web_contents->GetPrimaryMainFrame(), 0);
  ASSERT_TRUE(viewer);

  // The viewer frames the file once its service worker is ready.
  content::RenderFrameHost* file = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    file = content::ChildFrameAt(viewer, 0);
    return file && file->GetLastCommittedURL().path() == "/a%20b%231.txt";
  }));
  EXPECT_EQ(viewer_url.Resolve("/a%20b%231.txt"), file->GetLastCommittedURL());
  EXPECT_EQ("escaped", content::EvalJs(file, R"JS(
      new Promise(resolve => {
        const text = () => resolve(document.body.innerText);
        if (document.readyState === 'complete') {
          text();
        } else {
          addEventListener('load', text);
        }
      })
  )JS"));
}

// The browser prints a workspace file by finding the frame that displays it:
// the file frame inside the viewer the workspace named, and nothing else.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentPlatformBrowserTest,
                       FindsOnlyTheNamedViewersFileFrame) {
  auto* content = CreateOpfsWorkspace();
  CreateFile(content, "hello.txt", "hello world");
  content::WebContents* web_contents = content->GetWebContentsForTesting();
  content::RenderFrameHost* workspace = web_contents->GetPrimaryMainFrame();

  DisplayFile(web_contents, content->page_url(), "viewer", "hello.txt");
  content::RenderFrameHost* viewer = content::ChildFrameAt(workspace, 0);
  ASSERT_TRUE(viewer);
  content::RenderFrameHost* file = content::ChildFrameAt(viewer, 0);
  ASSERT_TRUE(file);
  EXPECT_EQ(ViewerURL(content->page_url()).Resolve("/hello.txt"),
            file->GetLastCommittedURL());
  EXPECT_EQ(file, FindLeoWorkspaceFileFrame(workspace, "viewer"));

  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace, "other"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace, ""));
  // Only ever looked for inside the workspace's own document.
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(viewer, "viewer"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(file, "viewer"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(nullptr, "viewer"));

  // A viewer that displays no file has nothing to print.
  ASSERT_TRUE(content::ExecJs(
      web_contents, content::JsReplace(R"JS(
      new Promise(resolve => {
        const frame = document.createElement('iframe');
        frame.name = 'empty';
        frame.onload = () => resolve();
        frame.src = $1;
        document.body.appendChild(frame);
      })
  )JS",
                                       ViewerURL(content->page_url()))));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace, "empty"));

  // Nor is a frame the workspace named which isn't its viewer.
  ASSERT_TRUE(content::ExecJs(web_contents, R"JS(
      new Promise(resolve => {
        const frame = document.createElement('iframe');
        frame.name = 'impostor';
        frame.onload = () => resolve();
        frame.src = 'about:blank';
        document.body.appendChild(frame);
      })
  )JS"));
  EXPECT_FALSE(FindLeoWorkspaceFileFrame(workspace, "impostor"));
}

// A file's script can fetch() other workspace files, which the viewer's service
// worker serves from the workspace, but nothing outside the viewer's origin,
// not even the workspace page itself.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentPlatformBrowserTest,
                       FileCanFetchOnlyWorkspaceFiles) {
  auto* content = CreateOpfsWorkspace();
  CreateFile(content, "app/data.json", R"({"greeting": "hello"})");
  CreateFile(content, "app/index.html", "<!doctype html><p>Hello, fetch</p>");
  content::WebContents* web_contents = content->GetWebContentsForTesting();
  DisplayFile(web_contents, content->page_url(), "viewer", "app/index.html");
  content::RenderFrameHost* viewer =
      content::ChildFrameAt(web_contents->GetPrimaryMainFrame(), 0);
  ASSERT_TRUE(viewer);
  content::RenderFrameHost* file = content::ChildFrameAt(viewer, 0);
  ASSERT_TRUE(file);
  ASSERT_EQ(ViewerURL(content->page_url()).Resolve("/app/index.html"),
            file->GetLastCommittedURL());

  // Relative to the file, as a generated page would reference it.
  EXPECT_EQ("hello", content::EvalJs(file, R"JS(
      fetch('data.json').then(response => response.json())
                        .then(json => json.greeting)
  )JS"));

  // Evaluates to the CSP directive that blocked fetching $1, or to
  // "not blocked" if the fetch went ahead.
  static constexpr char kBlockingDirectiveJs[] = R"JS(
      new Promise(resolve => {
        addEventListener('securitypolicyviolation',
                         event => resolve(event.effectiveDirective),
                         {once: true});
        fetch($1).then(() => resolve('not blocked'), () => {});
      })
  )JS";
  EXPECT_EQ("connect-src",
            content::EvalJs(file, content::JsReplace(kBlockingDirectiveJs,
                                                     content->page_url())));
  EXPECT_EQ("connect-src",
            content::EvalJs(file, content::JsReplace(kBlockingDirectiveJs,
                                                     "https://example.com/")));
}

// A file's script can't reach the network through WebRTC, which CSP's
// connect-src doesn't cover: the service worker serves files with a
// Connection-Allowlist that blocks it. The viewer, served without one, can
// connect the same way, which shows the file's connection fails because of the
// allowlist and not because WebRTC doesn't work here.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentPlatformBrowserTest,
                       FileCannotMakeWebRtcConnection) {
  // Connects two peer connections to each other, evaluating to "connected" if
  // both connect, or "blocked" if both fail.
  static constexpr char kTryConnectJs[] = R"JS(
      (async () => {
        const pc1 = new RTCPeerConnection();
        const pc2 = new RTCPeerConnection();
        const settled = pc => new Promise(resolve => {
          pc.oniceconnectionstatechange = () => {
            if (['connected', 'completed', 'failed'].includes(
                    pc.iceConnectionState)) {
              resolve(pc.iceConnectionState !== 'failed');
            }
          };
        });
        const connected = Promise.all([settled(pc1), settled(pc2)]);
        // A data channel makes the offer negotiate a transport.
        pc1.createDataChannel('test');
        pc1.onicecandidate = ({candidate}) => pc2.addIceCandidate(candidate);
        pc2.onicecandidate = ({candidate}) => pc1.addIceCandidate(candidate);
        await pc1.setLocalDescription(await pc1.createOffer());
        await pc2.setRemoteDescription(pc1.localDescription);
        await pc2.setLocalDescription(await pc2.createAnswer());
        await pc1.setRemoteDescription(pc2.localDescription);
        const [connected1, connected2] = await connected;
        pc1.close();
        pc2.close();
        if (connected1 && connected2) {
          return 'connected';
        }
        return !connected1 && !connected2 ? 'blocked' : 'inconsistent';
      })()
  )JS";

  // Some test machines, Android bots among them, have no network interface but
  // loopback. WebRTC only gathers loopback candidates when told it may, and
  // only enumerates interfaces at all for a page with camera or microphone
  // permission, so without both the viewer's ICE would never settle. Granting
  // the file the permission too only makes it more able to connect, if its
  // allowlist didn't stop it.
  content::SetPermissionControllerOverride(
      chrome_test_utils::GetProfile(this)->GetPermissionController(),
      /*requesting_origin=*/std::nullopt, /*embedding_origin=*/std::nullopt,
      blink::PermissionType::VIDEO_CAPTURE,
      blink::mojom::PermissionStatus::GRANTED);

  auto* content = CreateOpfsWorkspace();
  CreateFile(content, "page.html", "<!doctype html><p>Hello, WebRTC</p>");
  content::WebContents* web_contents = content->GetWebContentsForTesting();
  DisplayFile(web_contents, content->page_url(), "viewer", "page.html");
  content::RenderFrameHost* viewer =
      content::ChildFrameAt(web_contents->GetPrimaryMainFrame(), 0);
  ASSERT_TRUE(viewer);
  content::RenderFrameHost* file = content::ChildFrameAt(viewer, 0);
  ASSERT_TRUE(file);
  ASSERT_EQ(ViewerURL(content->page_url()).Resolve("/page.html"),
            file->GetLastCommittedURL());

  EXPECT_EQ("connected", content::EvalJs(viewer, kTryConnectJs));
  EXPECT_EQ("blocked", content::EvalJs(file, kTryConnectJs));
}

#if BUILDFLAG(ENABLE_PRINTING)
// The workspace page asks the browser to print the file its named viewer
// displays, and gets back that file, as laid out by Blink, as a PDF. The file
// sets its own page size, so the PDF's page size shows which document was
// printed.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentPlatformBrowserTest,
                       PrintsTheDisplayedFileToPdf) {
  auto* content = CreateOpfsWorkspace();
  CreateFile(content, "page.html",
             "<!doctype html><style>@page { size: 2in 3in; margin: 0 }</style>"
             "<p>Hello, PDF</p>");
  content::WebContents* web_contents = content->GetWebContentsForTesting();
  DisplayFile(web_contents, content->page_url(), "viewer", "page.html");

  // Bound the way the page binds it.
  auto* ui = web_contents->GetWebUI()->GetController()->GetAs<LeoWorkspaceUI>();
  ASSERT_TRUE(ui);
  mojo::Remote<mojom::LeoWorkspaceHandler> handler;
  ui->BindInterface(handler.BindNewPipeAndPassReceiver());

  {
    base::test::TestFuture<base::expected<mojo_base::BigBuffer, std::string>>
        printed;
    handler->PrintFileToPdf("viewer", /*landscape=*/false,
                            printed.GetCallback());
    const auto& pdf = printed.Get();
    ASSERT_TRUE(pdf.has_value()) << pdf.error();
    const std::string_view bytes = base::as_string_view(pdf->byte_span());
    EXPECT_TRUE(bytes.starts_with("%PDF-"));
    // 2x3 inches is 144x216 points.
    EXPECT_EQ("0 0 144 216", PdfMediaBox(bytes));
  }

  // A viewer the page hasn't framed has nothing to print.
  {
    base::test::TestFuture<base::expected<mojo_base::BigBuffer, std::string>>
        printed;
    handler->PrintFileToPdf("other", /*landscape=*/false,
                            printed.GetCallback());
    EXPECT_EQ(base::unexpected("The file to print is not being displayed"),
              printed.Get());
  }

  // A file the viewer couldn't load is displayed as the service worker's error
  // page. The viewer tells the workspace so, and the browser won't print the
  // error page in its place either.
  DisplayFile(web_contents, content->page_url(), "missing", "missing.html",
              "FILE_DISPLAY_FAILED");
  {
    base::test::TestFuture<base::expected<mojo_base::BigBuffer, std::string>>
        printed;
    handler->PrintFileToPdf("missing", /*landscape=*/false,
                            printed.GetCallback());
    EXPECT_EQ(
        base::unexpected("The file to print could not be loaded (HTTP 404)"),
        printed.Get());
  }
}

// html_to_pdf renders a workspace file exactly as the viewer displays it, and
// saves it to the workspace as a PDF. The file's own stylesheet, referenced by
// relative path, sets the page size, so the PDF's page size shows that the file
// was rendered with the resources it references, served from the workspace by
// the viewer's service worker. The file name has a space in it, which has to
// survive the trip through the viewer's URLs.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentPlatformBrowserTest,
                       HtmlToPdfSavesAPdfOfTheRenderedFile) {
  auto* content = CreateOpfsWorkspace();
  CreateFile(content, "docs/print.css", "@page { size: 2in 3in; margin: 0 }");
  CreateFile(content, "docs/my page.html",
             "<!doctype html><link rel=\"stylesheet\" href=\"print.css\">"
             "<p>Hello, PDF</p>");
  content::WebContents* web_contents = content->GetWebContentsForTesting();

  const std::string text =
      RunTool(content, "html_to_pdf",
              base::DictValue().Set("path", "docs/my page.html"));
  EXPECT_THAT(text, ::testing::StartsWith("Created docs/my page.pdf ("));
  EXPECT_THAT(text, ::testing::EndsWith(" bytes) from docs/my page.html"));

  // Read back as Latin-1, so every byte is one character.
  const std::string pdf = content::EvalJs(web_contents, R"JS(
      (async () => {
        const root = await navigator.storage.getDirectory();
        const docs = await root.getDirectoryHandle('docs');
        const file = await (await docs.getFileHandle('my page.pdf')).getFile();
        return Array.from(new Uint8Array(await file.arrayBuffer()),
                          byte => String.fromCharCode(byte)).join('');
      })()
  )JS")
                              .ExtractString();
  EXPECT_THAT(pdf, ::testing::StartsWith("%PDF-"));
  // 2x3 inches is 144x216 points.
  EXPECT_EQ("0 0 144 216", PdfMediaBox(pdf));

  // The viewer it was rendered in is gone again.
  EXPECT_FALSE(content::ChildFrameAt(web_contents->GetPrimaryMainFrame(), 0));
}
#endif  // BUILDFLAG(ENABLE_PRINTING)

#if BUILDFLAG(ENABLE_PDF)
// pdf_to_text has the browser read the text of a workspace PDF. Only PDFs are
// read.
IN_PROC_BROWSER_TEST_F(WorkspaceAssociatedContentPlatformBrowserTest,
                       PdfToTextReadsAPdfsText) {
  auto* content = CreateOpfsWorkspace();
  CreateFile(content, "notes.pdf", "Not a PDF");
  EXPECT_EQ(
      "Error: could not extract the text of notes.pdf: The file is not a PDF",
      RunTool(content, "pdf_to_text",
              base::DictValue().Set("path", "notes.pdf")));

#if BUILDFLAG(ENABLE_PRINTING)
  // A PDF made by html_to_pdf has the text of the page it was made from.
  CreateFile(content, "docs/my page.html", "<!doctype html><p>Hello, PDF</p>");
  EXPECT_THAT(RunTool(content, "html_to_pdf",
                      base::DictValue().Set("path", "docs/my page.html")),
              ::testing::StartsWith("Created docs/my page.pdf ("));
  EXPECT_EQ("Hello, PDF",
            RunTool(content, "pdf_to_text",
                    base::DictValue().Set("path", "docs/my page.pdf")));
#endif  // BUILDFLAG(ENABLE_PRINTING)
}
#endif  // BUILDFLAG(ENABLE_PDF)

}  // namespace ai_chat

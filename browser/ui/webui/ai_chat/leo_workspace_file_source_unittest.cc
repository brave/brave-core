// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/leo_workspace_file_source.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/strcat.h"
#include "base/test/test_future.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/constants/webui_url_constants.h"
#include "chrome/browser/permissions/chrome_permissions_client.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/url_data_source.h"
#include "content/public/browser/web_ui_url_loader_factory.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/test_content_browser_client.h"
#include "content/public/test/test_utils.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/system/data_pipe_utils.h"
#include "net/base/net_errors.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation_test_helper.h"
#include "services/network/public/cpp/content_security_policy/content_security_policy.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "services/network/test/test_url_loader_client.h"
#include "storage/browser/file_system/file_system_context.h"
#include "storage/browser/file_system/file_system_url.h"
#include "storage/browser/file_system/open_file_system_mode.h"
#include "storage/browser/test/async_file_test_helper.h"
#include "storage/common/file_system/file_system_types.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/storage_key/storage_key.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace ai_chat {

namespace {

constexpr char kWorkspaceId[] = "0e3b5b6a-7a3c-4b8e-9d3f-2f6c1d0a9b7e";

// chrome-untrusted://<host>|path|.
GURL UntrustedURL(std::string_view host, std::string_view path = "/") {
  return GURL(base::StrCat({content::kChromeUIUntrustedScheme,
                            url::kStandardSchemeSeparator, host, path}));
}

std::string WorkspaceHost(std::string_view id = kWorkspaceId) {
  return base::StrCat({id, kAIChatLeoWorkspaceUIHostSuffix});
}

std::string ViewerHost(std::string_view id = kWorkspaceId) {
  return base::StrCat({kAIChatLeoWorkspaceViewUIHostPrefix, WorkspaceHost(id)});
}

}  // namespace

class LeoWorkspaceFileSourceTest : public testing::Test {
 protected:
  std::string Csp(network::mojom::CSPDirectiveName directive) {
    return source_.GetContentSecurityPolicy(directive);
  }

  std::string MimeType(std::string_view path) {
    return source_.GetMimeType(UntrustedURL(ViewerHost(), path));
  }

  LeoWorkspaceFileSource source_{ViewerHost()};
};

TEST_F(LeoWorkspaceFileSourceTest, ServesOnlyItsOwnHost) {
  EXPECT_EQ(UntrustedURL(ViewerHost()).spec(), source_.GetSource());
  EXPECT_TRUE(source_.ShouldServiceRequest(UntrustedURL(ViewerHost(), "/a"),
                                           nullptr, -1));
  EXPECT_FALSE(source_.ShouldServiceRequest(
      UntrustedURL(ViewerHost("1d9c1a52-5d0f-4c44-a6c4-0d4f3f2e8a11"), "/a"),
      nullptr, -1));
  EXPECT_FALSE(source_.ShouldServiceRequest(UntrustedURL(WorkspaceHost(), "/a"),
                                            nullptr, -1));
  EXPECT_FALSE(source_.ShouldServiceRequest(
      GURL(base::StrCat({content::kChromeUIScheme,
                         url::kStandardSchemeSeparator, ViewerHost(), "/a"})),
      nullptr, -1));
}

// The CSP is the one the workspace's service worker served files with, made
// stricter: frame-ancestors has no 'self', and child-src is 'none'.
TEST_F(LeoWorkspaceFileSourceTest, ServesFilesSandboxedWithTheirOwnCsp) {
  using network::mojom::CSPDirectiveName;
  // There is no directive slot for `sandbox`, so it has to be in another's.
  EXPECT_EQ("default-src 'none'; sandbox allow-scripts allow-same-origin;",
            Csp(CSPDirectiveName::DefaultSrc));
  EXPECT_EQ(base::StrCat({"frame-ancestors chrome-untrusted://",
                          WorkspaceHost(), " chrome://leo-ai/",
                          " chrome-untrusted://leo-ai-conversation-entries/;"}),
            Csp(CSPDirectiveName::FrameAncestors));
  // frame-ancestors is only sent along with X-Frame-Options: DENY.
  EXPECT_TRUE(source_.ShouldDenyXFrameOptions());
  EXPECT_EQ("connect-src 'none';", Csp(CSPDirectiveName::ConnectSrc));
  EXPECT_EQ("script-src 'self' 'unsafe-inline';",
            Csp(CSPDirectiveName::ScriptSrc));
  EXPECT_EQ("img-src 'self' data: blob:;", Csp(CSPDirectiveName::ImgSrc));
  // Model-written scripts don't use Trusted Types.
  EXPECT_EQ("", Csp(CSPDirectiveName::RequireTrustedTypesFor));
  EXPECT_EQ("", Csp(CSPDirectiveName::TrustedTypes));

  // The directives are joined without a separator, so each is a whole one.
  for (int i = static_cast<int>(CSPDirectiveName::kMinValue);
       i <= static_cast<int>(CSPDirectiveName::kMaxValue); ++i) {
    const auto directive = static_cast<CSPDirectiveName>(i);
    const std::string csp = Csp(directive);
    if (csp.empty()) {
      continue;
    }
    EXPECT_TRUE(csp.starts_with(network::ToString(directive) + " ")) << csp;
    EXPECT_TRUE(csp.ends_with(";")) << csp;
  }
}

// Other chrome-untrusted pages, such as the conversation frame, which renders
// model output, can't fetch a workspace's files.
TEST_F(LeoWorkspaceFileSourceTest, AllowsNoCrossOriginFetches) {
  EXPECT_EQ("", source_.GetAccessControlAllowOriginForOrigin(
                    "chrome-untrusted://leo-ai-conversation-entries"));
  EXPECT_EQ("", source_.GetAccessControlAllowOriginForOrigin(
                    base::StrCat({"chrome-untrusted://", WorkspaceHost()})));
  EXPECT_FALSE(source_.AllowCaching());
}

// The types the workspace page's own File objects have.
TEST_F(LeoWorkspaceFileSourceTest, TypesFilesByTheirExtension) {
  EXPECT_TRUE(source_.ShouldServeMimeTypeAsContentTypeHeader());
  EXPECT_EQ("text/html", MimeType("/index.html"));
  EXPECT_EQ("text/html", MimeType("/docs/my%20page.html"));
  EXPECT_EQ("text/html", MimeType("/index.html?type=.png#.css"));
  EXPECT_EQ("text/css", MimeType("/docs/print.css"));
  EXPECT_EQ("image/png", MimeType("/a.png"));
  EXPECT_EQ("text/plain", MimeType("/a.txt"));
  EXPECT_EQ("text/markdown", MimeType("/README.md"));
  EXPECT_EQ("video/mp4", MimeType("/clip.mp4"));
  // Unescaped first, as the file is looked up.
  EXPECT_EQ("text/html", MimeType("/index%2Ehtml"));

  EXPECT_EQ("application/octet-stream", MimeType("/script.py"));
  EXPECT_EQ("application/octet-stream", MimeType("/Makefile"));
  EXPECT_EQ("application/octet-stream", MimeType("/"));
  // Requests that fail are typed too.
  EXPECT_EQ("application/octet-stream", MimeType("/a%2Fb.html"));
  EXPECT_EQ("application/octet-stream", MimeType("/a%5Cb.html"));
  EXPECT_EQ("application/octet-stream", MimeType("/a%00.html"));
}

namespace {

// Lets chrome-untrusted origins have file systems, as the browser does, so the
// workspace page's origin private file system (OPFS) can hold files here.
class UntrustedFileSystemBrowserClient
    : public content::TestContentBrowserClient {
 public:
  void GetAdditionalAllowedSchemesForFileSystem(
      std::vector<std::string>* additional_schemes) override {
    additional_schemes->push_back(content::kChromeUIUntrustedScheme);
  }
};

// A response from the loader the browser serves WebUI pages through.
struct Response {
  int error = net::OK;
  scoped_refptr<net::HttpResponseHeaders> headers;
  // The length Blink takes the body to have.
  int64_t content_length = -1;
  std::string body;
};

}  // namespace

// Requests files through the WebUI URL loader, as a page does, rather than
// from the data source directly.
class LeoWorkspaceFileSourceLoaderTest
    : public ChromeRenderViewHostTestHarness {
 protected:
  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    // Every request checks the workspace's folder-access content settings
    // through PermissionsClient::Get(), which this sets.
    ChromePermissionsClient::GetInstance();
    content::URLDataSource::Add(
        profile(), std::make_unique<LeoWorkspaceFileSource>(ViewerHost()));
  }

  // Writes |data| to |name| in the workspace's OPFS.
  void WriteFile(std::string_view name, std::string_view data) {
    storage::FileSystemContext* context =
        profile()->GetDefaultStoragePartition()->GetFileSystemContext();
    base::test::TestFuture<storage::FileSystemURL, std::string,
                           base::File::Error>
        opened;
    context->OpenFileSystem(
        blink::StorageKey::CreateFirstParty(
            url::Origin::Create(UntrustedURL(WorkspaceHost()))),
        /*bucket=*/std::nullopt, storage::kFileSystemTypeTemporary,
        storage::OPEN_FILE_SYSTEM_CREATE_IF_NONEXISTENT,
        opened.GetCallback<const storage::FileSystemURL&, const std::string&,
                           base::File::Error>());
    ASSERT_EQ(base::File::FILE_OK, opened.Get<2>());
    const storage::FileSystemURL& root = opened.Get<0>();
    storage::FileSystemURL url = context->CreateCrackedFileSystemURL(
        root.storage_key(), root.mount_type(),
        root.virtual_path().AppendASCII(name));
    if (root.bucket()) {
      url.SetBucket(*root.bucket());
    }
    ASSERT_EQ(
        base::File::FILE_OK,
        storage::AsyncFileTestHelper::CreateFileWithData(context, url, data));
  }

  // Loads |path| from the files' origin, with the Range header |range| if
  // given, as a file there loads another, e.g. a video.
  Response Load(std::string_view path,
                std::optional<std::string_view> range = std::nullopt) {
    return LoadFrom(url::Origin::Create(UntrustedURL(ViewerHost())), path,
                    range);
  }

  // Loads |path| from the files' origin as a page on |initiator| does.
  Response LoadFrom(const url::Origin& initiator,
                    std::string_view path,
                    std::optional<std::string_view> range = std::nullopt) {
    const GURL url = UntrustedURL(ViewerHost(), path);
    mojo::Remote<network::mojom::URLLoaderFactory> factory(
        content::CreateWebUIURLLoaderFactory(main_rfh(),
                                             content::kChromeUIUntrustedScheme,
                                             /*allowed_hosts=*/{}, initiator));
    network::ResourceRequest request;
    request.url = url;
    if (range) {
      request.headers.SetHeader(net::HttpRequestHeaders::kRange, *range);
    }
    mojo::PendingRemote<network::mojom::URLLoader> loader;
    network::TestURLLoaderClient client;
    factory->CreateLoaderAndStart(
        loader.InitWithNewPipeAndPassReceiver(), /*request_id=*/0,
        /*options=*/0, request, client.CreateRemote(),
        net::MutableNetworkTrafficAnnotationTag(TRAFFIC_ANNOTATION_FOR_TESTS));
    client.RunUntilComplete();

    Response response;
    response.error = client.completion_status().error_code;
    if (response.error == net::OK) {
      response.headers = client.response_head()->headers;
      response.content_length = client.response_head()->content_length;
      EXPECT_TRUE(mojo::BlockingCopyToString(client.response_body_release(),
                                             &response.body));
    }
    return response;
  }

 private:
  // Installed before the profile's storage is made, which reads it.
  UntrustedFileSystemBrowserClient browser_client_;
  content::ScopedContentBrowserClientSetting browser_client_setting_{
      &browser_client_};
};

// A range is sliced by the loader from the whole file and sent as a 200 with
// the slice's length, which Blink media adds to the offset it asked from to
// size the file. The headers, CSP included, are the whole file's.
TEST_F(LeoWorkspaceFileSourceLoaderTest, ServesARangeSlicedFromTheWholeFile) {
  WriteFile("a.txt", "0123456789");

  const Response whole = Load("/a.txt");
  ASSERT_EQ(net::OK, whole.error);
  EXPECT_EQ(200, whole.headers->response_code());
  EXPECT_EQ("0123456789", whole.body);
  EXPECT_EQ(10, whole.content_length);

  const Response part = Load("/a.txt", "bytes=2-5");
  ASSERT_EQ(net::OK, part.error);
  EXPECT_EQ(200, part.headers->response_code());
  EXPECT_EQ("2345", part.body);
  EXPECT_EQ(4, part.content_length);
  for (const char* header :
       {"Content-Security-Policy", "Content-Type", "X-Frame-Options"}) {
    SCOPED_TRACE(header);
    EXPECT_TRUE(part.headers->GetNormalizedHeader(header));
    EXPECT_EQ(whole.headers->GetNormalizedHeader(header),
              part.headers->GetNormalizedHeader(header));
  }
  EXPECT_EQ("text/plain", part.headers->GetNormalizedHeader("Content-Type"));

  EXPECT_EQ(net::ERR_REQUEST_RANGE_NOT_SATISFIABLE,
            Load("/a.txt", "bytes=10-").error);
  EXPECT_EQ(net::ERR_FAILED, Load("/missing.txt", "bytes=0-").error);
}

// Other chrome-untrusted pages, such as the conversation frame, which renders
// model output, can't fetch a workspace's files. Nor can the workspace page,
// which only frames them.
TEST_F(LeoWorkspaceFileSourceLoaderTest, RejectsRequestsFromOtherOrigins) {
  WriteFile("a.txt", "0123456789");
  ASSERT_EQ(net::OK, Load("/a.txt").error);
  for (const GURL& initiator :
       {GURL(kAIChatUntrustedConversationUIURL), UntrustedURL(WorkspaceHost()),
        UntrustedURL(ViewerHost("1d9c1a52-5d0f-4c44-a6c4-0d4f3f2e8a11"))}) {
    SCOPED_TRACE(initiator.spec());
    EXPECT_EQ(net::ERR_FAILED,
              LoadFrom(url::Origin::Create(initiator), "/a.txt").error);
  }
}

}  // namespace ai_chat

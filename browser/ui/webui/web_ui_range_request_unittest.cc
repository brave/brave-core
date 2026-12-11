/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <string>
#include <utility>

#include "base/memory/ref_counted_memory.h"
#include "chrome/test/base/testing_profile.h"
#include "content/public/browser/url_data_source.h"
#include "content/public/browser/web_ui_url_loader_factory.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/browser_task_environment.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/system/data_pipe_utils.h"
#include "net/http/http_byte_range.h"
#include "net/http/http_request_headers.h"
#include "net/traffic_annotation/network_traffic_annotation_test_helper.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "services/network/test/test_url_loader_client.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace {

constexpr char kTestHost[] = "brave-range-test";
constexpr char kWholeResource[] = "abcdefghij";
constexpr char kRangeResource[] = "0123456789";

// Serves different bytes through the whole and the range requests, so that a
// response shows which of the two answered it.
class RangeTestDataSource : public content::URLDataSource {
 public:
  std::string GetSource() override { return kTestHost; }

  void StartDataRequest(const GURL& url,
                        const content::WebContents::Getter& wc_getter,
                        GotDataCallback callback) override {
    std::move(callback).Run(
        base::MakeRefCounted<base::RefCountedString>(kWholeResource));
  }

  void StartRangeDataRequest(const GURL& url,
                             const content::WebContents::Getter& wc_getter,
                             const net::HttpByteRange& range,
                             GotRangeDataCallback callback) override {
    const std::string resource = kRangeResource;
    RangeDataResult result;
    result.buffer =
        base::MakeRefCounted<base::RefCountedString>(resource.substr(
            range.first_byte_position(),
            range.last_byte_position() - range.first_byte_position() + 1));
    result.range = range;
    result.file_size = resource.size();
    result.mime_type = "video/mp4";
    std::move(callback).Run(std::move(result));
  }

  bool SupportsRangeRequests(const GURL& url) const override { return true; }

  std::string GetMimeType(const GURL& url) override { return "video/mp4"; }
};

}  // namespace

TEST(WebUIRangeRequestTest, RangeRequestsReachTheSourceRangeHandler) {
  content::BrowserTaskEnvironment task_environment;
  TestingProfile profile;
  content::URLDataSource::Add(&profile,
                              std::make_unique<RangeTestDataSource>());

  const GURL url(std::string(content::kChromeUIScheme) + "://" + kTestHost +
                 "/video");
  const url::Origin origin = url::Origin::Create(url);
  mojo::Remote<network::mojom::URLLoaderFactory> loader_factory(
      content::CreateWebUIURLLoaderFactoryForWorker(
          &profile, content::kChromeUIScheme, /*allowed_hosts=*/{}, origin));

  network::ResourceRequest request;
  request.url = url;
  request.request_initiator = origin;
  request.headers.SetHeader(net::HttpRequestHeaders::kRange, "bytes=2-4");

  mojo::PendingRemote<network::mojom::URLLoader> loader;
  network::TestURLLoaderClient loader_client;
  loader_factory->CreateLoaderAndStart(
      loader.InitWithNewPipeAndPassReceiver(), /*request_id=*/0,
      /*options=*/0, request, loader_client.CreateRemote(),
      net::MutableNetworkTrafficAnnotationTag(TRAFFIC_ANNOTATION_FOR_TESTS));
  loader_client.RunUntilComplete();

  ASSERT_EQ(loader_client.completion_status().error_code, net::OK);
  ASSERT_TRUE(loader_client.response_head());
  EXPECT_EQ(loader_client.response_head()->headers->response_code(), 206);
  EXPECT_EQ(loader_client.response_head()->headers->GetNormalizedHeader(
                "Content-Range"),
            "bytes 2-4/10");

  std::string body;
  ASSERT_TRUE(
      mojo::BlockingCopyToString(loader_client.response_body_release(), &body));
  EXPECT_EQ(body, "234");
}

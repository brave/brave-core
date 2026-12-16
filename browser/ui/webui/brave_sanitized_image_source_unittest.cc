// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/brave_sanitized_image_source.h"

#include <memory>
#include <string>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/scoped_refptr.h"
#include "base/path_service.h"
#include "base/test/bind.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/testing_profile.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_task_environment.h"
#include "net/http/http_request_headers.h"
#include "services/data_decoder/public/cpp/test_support/in_process_data_decoder.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/codec/png_codec.h"
#include "url/url_util.h"

namespace {
constexpr char kValidImage[] = "ad_banner.png";
constexpr char kPaddedImage[] = "padded.png.pad";
constexpr char kInvalidImage[] = "normal.js";

std::string LoadTestFile(const std::string& name) {
  base::FilePath path = base::PathService::CheckedGet(brave::DIR_TEST_DATA);
  path = path.AppendASCII(name);

  base::ScopedAllowBlockingForTesting allow_blocking;
  std::string contents;
  base::ReadFileToString(path, &contents);
  return contents;
}

std::string EncodeQuery(const std::string& query) {
  url::RawCanonOutputT<char> buffer;
  url::EncodeUriComponent(query, &buffer);
  return std::string(buffer.view());
}

}  // namespace

class BraveSanitizedImageSourceTest : public testing::Test {
 public:
  BraveSanitizedImageSourceTest()
      : source_(
            &profile_,
            base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
                &test_url_loader_factory_),
            /*serve_untrusted=*/false) {
    source_.set_pcdn_domain_for_testing("pcdn.brave.com");
  }
  ~BraveSanitizedImageSourceTest() override = default;

  scoped_refptr<base::RefCountedMemory> Decode(
      const GURL& url,
      const std::string& filename,
      const std::string& target_size = "") {
    std::string data = LoadTestFile(filename);
    GURL image_url = GURL(
        "chrome://brave-image/?url=" + EncodeQuery(url.spec()) +
        (target_size.empty() ? ""
                             : "&target_size=" + EncodeQuery(target_size)));
    base::RepeatingCallback<void(const network::ResourceRequest&)> interceptor =
        base::BindLambdaForTesting(
            [&](const network::ResourceRequest& request) {
              const auto accept_header = request.headers.GetHeader("Accept");
              ASSERT_TRUE(accept_header.has_value());
              EXPECT_NE(accept_header->find("image/webp"), std::string::npos);

              const auto user_agent = request.headers.GetHeader(
                  net::HttpRequestHeaders::kUserAgent);

              const bool is_pcdn = url.host() == "pcdn.brave.com";

              ASSERT_EQ(user_agent.has_value(), is_pcdn);

              const auto accept_language = request.headers.GetHeader(
                  net::HttpRequestHeaders::kAcceptLanguage);
              ASSERT_EQ(accept_language.has_value(), is_pcdn);
            });
    test_url_loader_factory_.SetInterceptor(std::move(interceptor));
    test_url_loader_factory_.AddResponse(url.spec(), std::move(data));

    base::test::TestFuture<scoped_refptr<base::RefCountedMemory>> future;
    source_.StartDataRequest(image_url, content::WebContents::Getter(),
                             future.GetCallback());
    return future.Take();
  }

  void ExpectBlockLocalRequest(const std::string& image_url_spec) {
    const GURL image_url(image_url_spec);
    source_.StartDataRequest(
        GURL("chrome://brave-image/?url=" + EncodeQuery(image_url_spec)),
        content::WebContents::Getter(), base::DoNothing());
    test_url_loader_factory_.WaitForRequest(image_url);
    bool block_local_requested = false;
    for (const auto& pending_request :
         *test_url_loader_factory_.pending_requests()) {
      if (pending_request.request.url == image_url) {
        block_local_requested =
            (pending_request.options &
             network::mojom::kURLLoadOptionBlockLocalRequest) != 0;
      }
    }
    EXPECT_TRUE(block_local_requested);
  }

 private:
  content::BrowserTaskEnvironment task_environment_;

  data_decoder::test::InProcessDataDecoder data_decoder_;
  network::TestURLLoaderFactory test_url_loader_factory_;

  TestingProfile profile_;
  BraveSanitizedImageSource source_;
};

TEST_F(BraveSanitizedImageSourceTest, ImageIsDecoded) {
  auto url = GURL("https://example.com/image.png");
  EXPECT_TRUE(Decode(url, kValidImage));
}

TEST_F(BraveSanitizedImageSourceTest, ImageIsDecodedAndResized) {
  // original size is 204x212
  auto url = GURL("https://example.com/image.png");

  struct TestCase {
    std::string size;
    int width;
    int height;
  } kTestCases[] = {
      // height = the target height, width has some room to be cropped
      {"10x20", 19, 20},
      // width = the target width, height has some room to be cropped
      {"40x10", 40, 41},
      // the target size is larger than the original size, so the image is not
      // resized
      {"400x3000", 204, 212},
  };

  for (const auto& test_case : kTestCases) {
    SCOPED_TRACE(test_case.size);
    auto result = Decode(url, kValidImage, test_case.size);
    ASSERT_TRUE(result);
    // Check the result is PNG resized to 19x20 (to be cutted to 10x20)
    auto bitmap = gfx::PNGCodec::Decode(base::as_byte_span(*result),
                                        gfx::PNGCodec::FORMAT_BGRA);
    ASSERT_TRUE(bitmap);
    EXPECT_EQ(bitmap->width, test_case.width);
    EXPECT_EQ(bitmap->height, test_case.height);
  }
}

TEST_F(BraveSanitizedImageSourceTest, PaddedImageIsDecoded) {
  auto url = GURL("https://pcdn.brave.com/image.png.pad");
  EXPECT_TRUE(Decode(url, kPaddedImage));
}

TEST_F(BraveSanitizedImageSourceTest, InvalidPaddedImageIsNotDecoded) {
  auto url = GURL("https://example.com/image.png.pad");
  EXPECT_FALSE(Decode(url, kInvalidImage));
}

TEST_F(BraveSanitizedImageSourceTest, PaddedImageWithoutDotPadIsNotDecoded) {
  auto url = GURL("https://pcdn.brave.com/image.png");
  EXPECT_FALSE(Decode(url, kPaddedImage));
}

TEST_F(BraveSanitizedImageSourceTest, PaddedImageOnNonBraveCDNIsNotDecoded) {
  auto url = GURL("https://example.com/image.png.pad");
  EXPECT_FALSE(Decode(url, kPaddedImage));
}

TEST_F(BraveSanitizedImageSourceTest, DotPadOnNonBraveCDNButValidIsDecoded) {
  auto url = GURL("https://example.com/image.png.pad");
  EXPECT_TRUE(Decode(url, kValidImage));
}

TEST_F(BraveSanitizedImageSourceTest,
       LocalAndLoopbackUrlsBlockLocalRequest) {
  const char* kBlockedUrls[] = {
      "https://127.0.0.1:8377/icon.png",
      "https://[::ffff:127.0.0.1]:8377/icon.png",
      "https://192.168.1.10/icon.png",
      "https://localhost:8377/icon.png",
      "https://menu.local/icon.png",
  };
  for (const auto* image_url : kBlockedUrls) {
    SCOPED_TRACE(image_url);
    ExpectBlockLocalRequest(image_url);
  }
}

TEST(BraveSanitizedImageSourceAccessControlTest, AllowsBraveNewsWhenUntrusted) {
  content::BrowserTaskEnvironment task_environment;
  network::TestURLLoaderFactory test_url_loader_factory;
  TestingProfile profile;
  auto url_loader_factory =
      base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
          &test_url_loader_factory);
  BraveSanitizedImageSource untrusted_source(&profile, url_loader_factory,
                                             /*serve_untrusted=*/true);
  BraveSanitizedImageSource trusted_source(&profile, url_loader_factory,
                                           /*serve_untrusted=*/false);

  EXPECT_EQ(untrusted_source.GetAccessControlAllowOriginForOrigin(
                "chrome-untrusted://news"),
            "chrome-untrusted://news");
  EXPECT_EQ(untrusted_source.GetAccessControlAllowOriginForOrigin(
                "chrome-untrusted://market-display"),
            "");
  EXPECT_EQ(trusted_source.GetAccessControlAllowOriginForOrigin(
                "chrome-untrusted://news"),
            "");
}



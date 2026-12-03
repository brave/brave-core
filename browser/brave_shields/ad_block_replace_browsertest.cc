/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_shields/core/test/ad_block_unit_test_helper.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

using net::test_server::BasicHttpResponse;
using net::test_server::HttpRequest;
using net::test_server::HttpResponse;

constexpr char kText[] = "foo foo baz";
constexpr char kRewrittenText[] = "bar bar baz";

// Matches kMaxBodySize in ad_block_replace_body_handler.cc.
constexpr size_t kMaxBodySize = 10 * 1024 * 1024;

constexpr size_t kMultiChunkFillerSize = 1024 * 1024;

std::unique_ptr<HttpResponse> HandleRequest(const HttpRequest& request) {
  std::string content_type = "text/plain";
  std::string content;
  const std::string& path = request.relative_url;
  if (path == "/empty.html") {
    content_type = "text/html";
  } else if (path == "/script_page.html") {
    content_type = "text/html";
    content = "<script src=\"/replace-test/script.js\"></script>";
  } else if (path == "/iframe_page.html") {
    content_type = "text/html";
    content = "<iframe src=\"/replace-test/document.html\"></iframe>";
  } else if (path == "/replace-test/document.html") {
    content_type = "text/html";
    content = "<body>foo</body>";
  } else if (path == "/replace-test/latin1.html") {
    content_type = "text/html; charset=iso-8859-1";
    content = "<body>foo</body>";
  } else if (path == "/replace-test/too_large.html") {
    content_type = "text/html";
    content = base::StrCat(
        {"<body>foo", std::string(kMaxBodySize + 1, ' '), "foo</body>"});
  } else if (path == "/replace-test/script.js") {
    content_type = "application/javascript";
    content = "window.value = 'foo';";
  } else if (path == "/replace-test/text.txt" || path == "/plain/text.txt") {
    content = kText;
  } else if (path == "/replace-test/utf8.txt") {
    content_type = "text/plain; charset=utf-8";
    content = "\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 foo";
  } else if (path == "/replace-test/latin1.txt") {
    content_type = "text/plain; charset=iso-8859-1";
    content = kText;
  } else if (path == "/replace-test/invalid_utf8.txt") {
    content = "foo \xE9";
  } else if (path == "/replace-test/multi_chunk.txt") {
    content =
        base::StrCat({"foo", std::string(kMultiChunkFillerSize, 'x'), "foo"});
  } else if (path == "/replace-test/too_large.txt") {
    content = base::StrCat({std::string(kMaxBodySize + 1, 'x'), "foo"});
  } else {
    return nullptr;
  }

  auto response = std::make_unique<BasicHttpResponse>();
  response->set_code(net::HTTP_OK);
  response->set_content_type(content_type);
  response->set_content(content);
  return response;
}

}  // namespace

class AdBlockReplaceBrowserTestBase : public PlatformBrowserTest {
 public:
  explicit AdBlockReplaceBrowserTestBase(bool feature_enabled) {
    scoped_feature_list_.InitWithFeatureState(
        brave_shields::features::kBraveAdblockReplaceRules, feature_enabled);
  }

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();
    brave_shields::AddReplaceRuleForTesting(
        g_brave_browser_process->ad_block_service(), "replace-test",
        {.pattern = "foo", .replacement = "bar", .flags = "g"});
    brave_shields::AddReplaceRuleForTesting(
        g_brave_browser_process->ad_block_service(), "replace-test",
        {.pattern = "\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82",
         .replacement = "\xD0\xBC\xD0\xB8\xD1\x80",
         .flags = "g"});
    embedded_test_server()->RegisterRequestHandler(
        base::BindRepeating(&HandleRequest));
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(content::NavigateToURL(
        web_contents(), embedded_test_server()->GetURL("/empty.html")));
  }

  void TearDownOnMainThread() override {
    brave_shields::ClearReplaceRulesForTesting(
        g_brave_browser_process->ad_block_service());
    PlatformBrowserTest::TearDownOnMainThread();
  }

  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  std::string FetchText(const std::string& path) {
    return content::EvalJs(
               web_contents(),
               content::JsReplace("fetch($1).then(r => r.text())", path))
        .ExtractString();
  }

  // Returns "<length>:<first 3 chars><last 3 chars>" of the fetched body.
  std::string FetchSummary(const std::string& path) {
    return content::EvalJs(web_contents(),
                           content::JsReplace(
                               "fetch($1).then(r => r.text()).then(t => "
                               "t.length + ':' + t.slice(0, 3) + t.slice(-3))",
                               path))
        .ExtractString();
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

class AdBlockReplaceBrowserTest : public AdBlockReplaceBrowserTestBase {
 public:
  AdBlockReplaceBrowserTest() : AdBlockReplaceBrowserTestBase(true) {}
};

class AdBlockReplaceDisabledBrowserTest : public AdBlockReplaceBrowserTestBase {
 public:
  AdBlockReplaceDisabledBrowserTest() : AdBlockReplaceBrowserTestBase(false) {}
};

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest, FetchBodyIsRewritten) {
  EXPECT_EQ(kRewrittenText, FetchText("/replace-test/text.txt"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest, ScriptBodyIsRewritten) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(), embedded_test_server()->GetURL("/script_page.html")));
  EXPECT_EQ("bar", content::EvalJs(web_contents(), "window.value"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest, UnmatchedUrlIsNotRewritten) {
  EXPECT_EQ(kText, FetchText("/plain/text.txt"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest, Utf8BodyIsRewritten) {
  EXPECT_EQ("\xD0\xBC\xD0\xB8\xD1\x80 bar",
            FetchText("/replace-test/utf8.txt"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest,
                       NonUtf8CharsetIsNotRewritten) {
  EXPECT_EQ(kText, FetchText("/replace-test/latin1.txt"));
}

// fetch() decodes the body as UTF-8, so "\xE9" becomes U+FFFD.
IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest,
                       InvalidUtf8BodyIsNotRewritten) {
  EXPECT_EQ("foo \xEF\xBF\xBD", FetchText("/replace-test/invalid_utf8.txt"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest, MultiChunkBodyIsRewritten) {
  EXPECT_EQ(base::StrCat(
                {base::NumberToString(kMultiChunkFillerSize + 6), ":barbar"}),
            FetchSummary("/replace-test/multi_chunk.txt"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest, TooLargeBodyIsNotRewritten) {
  EXPECT_EQ(base::StrCat({base::NumberToString(kMaxBodySize + 4), ":xxxfoo"}),
            FetchSummary("/replace-test/too_large.txt"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest, DocumentIsRewritten) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(),
      embedded_test_server()->GetURL("/replace-test/document.html")));
  EXPECT_EQ("bar",
            content::EvalJs(web_contents(), "document.body.textContent"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest,
                       NonUtf8CharsetDocumentIsNotRewritten) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(),
      embedded_test_server()->GetURL("/replace-test/latin1.html")));
  EXPECT_EQ("foo",
            content::EvalJs(web_contents(), "document.body.textContent"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest, SubframeDocumentIsRewritten) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(), embedded_test_server()->GetURL("/iframe_page.html")));
  EXPECT_EQ("bar", content::EvalJs(web_contents(),
                                   "document.querySelector('iframe')"
                                   ".contentDocument.body.textContent"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceBrowserTest,
                       TooLargeDocumentIsNotRewritten) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(),
      embedded_test_server()->GetURL("/replace-test/too_large.html")));
  EXPECT_EQ("foofoo", content::EvalJs(web_contents(),
                                      "(t => t.slice(0, 3) + t.slice(-3))("
                                      "document.body.textContent.trim())"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceDisabledBrowserTest,
                       BodyIsNotRewrittenWhenFeatureIsDisabled) {
  EXPECT_EQ(kText, FetchText("/replace-test/text.txt"));
}

IN_PROC_BROWSER_TEST_F(AdBlockReplaceDisabledBrowserTest,
                       DocumentIsNotRewrittenWhenFeatureIsDisabled) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(),
      embedded_test_server()->GetURL("/replace-test/document.html")));
  EXPECT_EQ("foo",
            content::EvalJs(web_contents(), "document.body.textContent"));
}

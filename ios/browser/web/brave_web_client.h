// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_WEB_BRAVE_WEB_CLIENT_H_
#define BRAVE_IOS_BROWSER_WEB_BRAVE_WEB_CLIENT_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ios/chrome/browser/web/model/chrome_web_client.h"

@class WKWebViewConfiguration;

class BraveWebClient : public ChromeWebClient {
 public:
  BraveWebClient();
  BraveWebClient(const BraveWebClient&) = delete;
  BraveWebClient& operator=(const BraveWebClient&) = delete;
  ~BraveWebClient() override;

  void SetLegacyUserAgent(const std::string& user_agent);

  // WebClient implementation.
  std::unique_ptr<web::WebMainParts> CreateWebMainParts() override;
  std::string GetUserAgent(web::UserAgentType type) const override;

  void AddAdditionalSchemes(Schemes* schemes) const override;
  bool IsAppSpecificURL(const GURL& url) const override;

  std::vector<web::JavaScriptFeature*> GetJavaScriptFeatures(
      web::BrowserState* browser_state) const override;

  bool EnableLongPressUIContextMenu() const override;
  bool EnableWebInspector(web::BrowserState* browser_state) const override;

  void PostBrowserURLRewriterCreation(
      web::BrowserURLRewriter* rewriter) override;

  void PrepareErrorPage(web::WebState* web_state,
                        const GURL& url,
                        NSError* error,
                        bool is_post,
                        bool is_off_the_record,
                        const std::optional<net::SSLInfo>& info,
                        int64_t navigation_id,
                        base::OnceCallback<void(NSString*)> callback) override;

  bool IsInsecureFormWarningEnabled(
      web::BrowserState* browser_state) const override;
  void BuildEditMenu(web::WebState* web_state,
                     id<UIMenuBuilder>) const override;

  bool ShouldBlockJavaScript(web::WebState* web_state,
                             NSURLRequest* request) override;
  NSString* GetUserAgentForRequest(web::WebState* web_state,
                                   web::UserAgentType user_agent_type,
                                   NSURLRequest* request) override;
  bool ShouldBlockUniversalLinks(web::WebState* web_state,
                                 NSURLRequest* request) override;
  bool ShouldBlockUniversalLinksForURL(web::BrowserState* browser_state,
                                       const GURL& url) const override;
  bool IsGlobalPrivacyControlEnabled(web::BrowserState* browser_state) override;
  NSURLRequest* GetAlternateRequest(web::WebState* web_state,
                                    NSURLRequest* request) override;

  bool CanRunOpenPanel(web::WebState* web_state) const override
      API_AVAILABLE(ios(18.4));
  void RunOpenPanel(web::WebState* web_state,
                    WKOpenPanelParameters* parameters,
                    WKFrameInfo* frame,
                    base::OnceCallback<void(NSArray<NSURL*>*)> completion)
      const override API_AVAILABLE(ios(18.4));

  void DidResetConfiguration(web::BrowserState* browser_state,
                             WKWebViewConfiguration* configuration) override;
  bool UseProfileWebViewConfigurationEnabled() override;
  bool IsSmoothScrollingSupported() const override;

 private:
  std::string legacy_user_agent_;
};

#endif  // BRAVE_IOS_BROWSER_WEB_BRAVE_WEB_CLIENT_H_

// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_WEB_WEBUI_BRAVE_WEB_UI_IOS_DATA_SOURCE_H_
#define BRAVE_IOS_WEB_WEBUI_BRAVE_WEB_UI_IOS_DATA_SOURCE_H_

#include <map>
#include <set>
#include <string>

#include "base/containers/flat_map.h"
#include "ios/web/webui/web_ui_ios_data_source_impl.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"

namespace web {
class BrowserState;
}

class BraveWebUIIOSDataSource : public web::WebUIIOSDataSourceImpl {
 public:
  static BraveWebUIIOSDataSource* Create(std::string_view source_name);

  static BraveWebUIIOSDataSource* CreateAndAdd(web::BrowserState* browser_state,
                                               std::string_view source_name);

  BraveWebUIIOSDataSource(const BraveWebUIIOSDataSource&) = delete;
  BraveWebUIIOSDataSource& operator=(const BraveWebUIIOSDataSource&) = delete;

  // Brave CSP's & Security implementation:
  virtual void SetSupportedScheme(std::string_view scheme);

  virtual void OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName directive,
      std::string_view value);

  virtual void AddFrameAncestor(const GURL& frame_ancestor);
  virtual void DisableTrustedTypesCSP();

  // Sends the Content-Security-Policy header built from the overrides above,
  // which iOS otherwise doesn't send. Override every directive the page
  // relies on: the untrusted defaults don't apply to sources named by host.
  void EnableContentSecurityPolicyHeader();

 protected:
  ~BraveWebUIIOSDataSource() override;

  virtual std::string GetMimeType(std::string_view path) const;

 private:
  class BraveInternalDataSource;
  friend class BraveInternalDataSource;

  explicit BraveWebUIIOSDataSource(std::string_view source_name);

  // Brave CSP's & Security variables:
  base::flat_map<network::mojom::CSPDirectiveName, std::string> csp_overrides_;
  std::set<GURL> frame_ancestors_;

  // Supported scheme if not one of the default supported schemes.
  std::optional<std::string> supported_scheme_;

  bool add_content_security_policy_ = false;
};

#endif  // BRAVE_IOS_WEB_WEBUI_BRAVE_WEB_UI_IOS_DATA_SOURCE_H_

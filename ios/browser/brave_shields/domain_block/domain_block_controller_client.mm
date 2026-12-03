// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_shields/domain_block/domain_block_controller_client.h"

#include <memory>

#include "brave/ios/browser/brave_shields/domain_block/domain_block_tab_storage.h"
#include "components/security_interstitials/core/metrics_helper.h"
#include "ios/components/security_interstitials/ios_blocking_page_metrics_helper.h"

namespace brave_shields {

namespace {

std::unique_ptr<security_interstitials::MetricsHelper> CreateMetricsHelper(
    web::WebState* web_state,
    const GURL& url) {
  security_interstitials::MetricsHelper::ReportDetails report_details;
  report_details.metric_prefix = "domain_block";
  return std::make_unique<security_interstitials::IOSBlockingPageMetricsHelper>(
      web_state, url, report_details);
}

}  // namespace

DomainBlockControllerClient::DomainBlockControllerClient(
    web::WebState* web_state,
    const GURL& request_url,
    const std::string& app_locale)
    : IOSBlockingPageControllerClient(
          web_state,
          CreateMetricsHelper(web_state, request_url),
          app_locale),
      request_url_(request_url) {}

DomainBlockControllerClient::~DomainBlockControllerClient() = default;

void DomainBlockControllerClient::GoBack() {
  if (CanGoBack()) {
    IOSBlockingPageControllerClient::GoBack();
    return;
  }
  // Interstitials opened without history (e.g. from Playlist) fall back to the
  // NTP rather than closing the tab.
  OpenUrlInCurrentTab(GURL("about://newtab"));
}

void DomainBlockControllerClient::Proceed() {
  DomainBlockTabStorage::GetOrCreate(web_state())->AllowDomain(request_url_);
  Reload();
}

}  // namespace brave_shields

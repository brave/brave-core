/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "chrome/browser/download/background_download_service_factory.h"

#include <memory>

#include "base/functional/bind.h"
#include "brave/components/brave_shields/core/browser/ad_block_subscription_download_client.h"
#include "chrome/browser/download/deferred_client_wrapper.h"
#include "components/download/public/background_service/clients.h"

namespace brave_shields {
class AdBlockSubscriptionServiceManager;
// Defined in //brave/browser/download:chromium_impl.
AdBlockSubscriptionServiceManager* GetAdBlockSubscriptionServiceManager();
}  // namespace brave_shields

namespace {

std::unique_ptr<download::Client> CreateAdBlockSubscriptionDownloadClient(
    Profile* profile) {
  return std::make_unique<brave_shields::AdBlockSubscriptionDownloadClient>(
      base::BindRepeating(
          &brave_shields::GetAdBlockSubscriptionServiceManager));
}

void BraveUpdateDownloadClients(download::DownloadClientMap& clients,
                                SimpleFactoryKey* key) {
  clients.emplace(
      download::DownloadClient::CUSTOM_LIST_SUBSCRIPTIONS,
      std::make_unique<download::DeferredClientWrapper>(
          base::BindOnce(&CreateAdBlockSubscriptionDownloadClient), key));

  // Do not download prediction models
  clients.erase(download::DownloadClient::OPTIMIZATION_GUIDE_PREDICTION_MODELS);
}

}  // namespace

#include <chrome/browser/download/background_download_service_factory.cc>

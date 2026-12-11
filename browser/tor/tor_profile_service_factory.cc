/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/tor/tor_profile_service_factory.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "base/check_is_test.h"
#include "base/no_destructor.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/tor/tor_profile_manager.h"
#include "brave/browser/tor/util.h"
#include "brave/components/tor/brave_tor_client_updater.h"
#include "brave/components/tor/brave_tor_pluggable_transport_updater.h"
#include "brave/components/tor/pref_names.h"
#include "brave/components/tor/tor_profile_service_impl.h"
#include "brave/components/tor/tor_utils.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/storage_partition.h"

// static
tor::TorProfileService* TorProfileServiceFactory::GetForContext(
    content::BrowserContext* context) {
  return GetForContext(context, true);
}

// static
tor::TorProfileService* TorProfileServiceFactory::GetForContext(
    content::BrowserContext* context,
    bool create) {
  return static_cast<tor::TorProfileService*>(
      GetInstance()->GetServiceForBrowserContext(context, create));
}

// static
TorProfileServiceFactory* TorProfileServiceFactory::GetInstance() {
  static base::NoDestructor<TorProfileServiceFactory> instance;
  return instance.get();
}

// static
void TorProfileServiceFactory::SetTorDisabled(bool disabled) {
  if (g_browser_process) {
    g_browser_process->local_state()->SetBoolean(tor::prefs::kTorDisabled,
                                                 disabled);
  }
}

// static
bool TorProfileServiceFactory::IsTorManaged(content::BrowserContext* context) {
  if (tor::IsIncognitoDisabledOrForced(context)) {
    return true;
  }
  if (g_browser_process) {
    return g_browser_process->local_state()
        ->FindPreference(tor::prefs::kTorDisabled)
        ->IsManaged();
  }
  return true;
}

// static
bool TorProfileServiceFactory::IsTorDisabled(content::BrowserContext* context) {
  Profile* profile = Profile::FromBrowserContext(context);
  if (profile->IsGuestSession()) {
    return true;
  }
  // Tor windows derive from a regular profile; profiles that don't (e.g.
  // System, Top Chrome WebUI) lack the prefs read below.
  if (!profile->GetOriginalProfile()->IsRegularProfile()) {
    return true;
  }
  if (tor::IsIncognitoDisabledOrForced(context)) {
    // Tor profile is derived from the incognito profile. If incognito is
    // disabled we can't create the tor profile. If incognito is forced then
    // browser forces incognito profile on creation (so created Tor profile
    // replaced by a new raw incognito profile).
    return true;
  }
  if (g_browser_process) {
    return g_browser_process->local_state()->GetBoolean(
        tor::prefs::kTorDisabled);
  }
  return false;
}

// static
void TorProfileServiceFactory::SetTorBridgesConfig(
    const tor::BridgesConfig& config) {
  if (g_browser_process) {
    g_browser_process->local_state()->SetDict(tor::prefs::kBridgesConfig,
                                              config.ToDict());
  }
}

// static
tor::BridgesConfig TorProfileServiceFactory::GetTorBridgesConfig() {
  if (!g_browser_process) {
    return {};
  }
  return tor::BridgesConfig::FromDict(g_browser_process->local_state()->GetDict(
                                          tor::prefs::kBridgesConfig))
      .value_or(tor::BridgesConfig());
}

// static
void TorProfileServiceFactory::SetTorCustomProxy(std::string_view address,
                                                 uint16_t port) {
  if (!g_browser_process || (GetTorCustomProxyAddress() == address &&
                             GetTorCustomProxyPort() == port)) {
    return;
  }
  TorProfileManager::GetInstance().CloseAllTorWindows();
  PrefService* local_state = g_browser_process->local_state();
  const bool was_bundled_tor = !tor::GetCustomProxy(*local_state);
  local_state->SetString(tor::prefs::kCustomProxyAddress, address);
  local_state->SetInteger(tor::prefs::kCustomProxyPort, port);

  // The user's own Tor proxy replaces the bundled Tor, so its components stop
  // updating and their files go. Switching back fetches them again.
  if (!was_bundled_tor || !tor::GetCustomProxy(*local_state)) {
    return;
  }
  if (!g_brave_browser_process) {
    CHECK_IS_TEST();
    return;
  }
  if (auto* tor_client_updater =
          g_brave_browser_process->tor_client_updater()) {
    tor_client_updater->Remove();
  } else {
    CHECK_IS_TEST();
  }
  if (auto* pluggable_transport_updater =
          g_brave_browser_process->tor_pluggable_transport_updater()) {
    pluggable_transport_updater->Remove();
  } else {
    CHECK_IS_TEST();
  }
}

// static
std::string TorProfileServiceFactory::GetTorCustomProxyAddress() {
  if (!g_browser_process) {
    return {};
  }
  return g_browser_process->local_state()->GetString(
      tor::prefs::kCustomProxyAddress);
}

// static
uint16_t TorProfileServiceFactory::GetTorCustomProxyPort() {
  if (!g_browser_process) {
    return 0;
  }
  return tor::GetCustomProxyPort(*g_browser_process->local_state());
}

TorProfileServiceFactory::TorProfileServiceFactory()
    : BrowserContextKeyedServiceFactory(
          "TorProfileService",
          BrowserContextDependencyManager::GetInstance()) {}

TorProfileServiceFactory::~TorProfileServiceFactory() = default;

std::unique_ptr<KeyedService>
TorProfileServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  tor::BraveTorClientUpdater* tor_client_updater = nullptr;
  tor::BraveTorPluggableTransportUpdater* tor_pluggable_transport_updater =
      nullptr;
  if (g_brave_browser_process) {
    tor_client_updater = g_brave_browser_process->tor_client_updater();
    tor_pluggable_transport_updater =
        g_brave_browser_process->tor_pluggable_transport_updater();
  }
  return std::make_unique<tor::TorProfileServiceImpl>(
      Profile::FromBrowserContext(context)
          ->GetOriginalProfile()
          ->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      context, g_browser_process->local_state(), tor_client_updater,
      tor_pluggable_transport_updater);
}

content::BrowserContext* TorProfileServiceFactory::GetBrowserContextToUse(
    content::BrowserContext* context) const {
  // Only grant service for tor context
  if (!context->IsTor()) {
    return nullptr;
  }
  return context;
}

// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/application_context/brave_application_context_impl.h"

#include <string>

#import "base/command_line.h"
#import "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_runner.h"
#include "brave/components/brave_component_updater/browser/brave_component.h"
#include "brave/components/brave_component_updater/browser/brave_component_updater_delegate.h"
#include "brave/components/brave_component_updater/browser/local_data_files_service.h"
#include "brave/components/brave_referrals/browser/brave_referrals_service.h"
#include "brave/components/brave_stats/browser/brave_stats_updater_util.h"
#include "brave/components/brave_sync/network_time_helper.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/debounce/core/browser/debounce_component_installer.h"
#include "brave/components/https_upgrade_exceptions/browser/https_upgrade_exceptions_service.h"
#include "brave/components/sponsored_content/sponsored_content_service.h"
#include "brave/components/url_sanitizer/core/browser/url_sanitizer_component_installer.h"
#include "brave/ios/browser/brave_referrals/referrals_service_delegate_ios.h"
#include "components/application_locale_storage/application_locale_storage.h"
#include "ios/chrome/browser/application_context/model/application_context_impl.h"
#include "ios/chrome/browser/shared/model/application_context/application_context.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/wallet_data_files_installer.h"
#include "brave/ios/browser/brave_wallet/wallet_data_files_installer_delegate_impl.h"
#endif

BraveApplicationContextImpl::BraveApplicationContextImpl(
    base::SequencedTaskRunner* local_state_task_runner,
    const base::CommandLine& command_line,
    const std::string& locale,
    const std::string& country)
    : ApplicationContextImpl(local_state_task_runner,
                             command_line,
                             locale,
                             country) {}

inline BraveApplicationContextImpl::~BraveApplicationContextImpl() = default;

// MARK: - ApplicationContextImpl

ukm::UkmRecorder* BraveApplicationContextImpl::GetUkmRecorder() {
  return nullptr;
}

gcm::GCMDriver* BraveApplicationContextImpl::GetGCMDriver() {
  return nullptr;
}

void BraveApplicationContextImpl::PreMainMessageLoopRun() {
  ApplicationContextImpl::PreMainMessageLoopRun();

  brave_sync::NetworkTimeHelper::GetInstance()->SetNetworkTimeTracker(
      GetNetworkTimeTracker(),
      base::SingleThreadTaskRunner::GetCurrentDefault());
}

void BraveApplicationContextImpl::StartTearDown() {
  if (sponsored_content_service_) {
    // Must run before `ApplicationContextImpl::StartTearDown()` below resets
    // `metrics_services_manager_`, which owns `VariationsService`, so the
    // raw pointer to it cannot dangle.
    sponsored_content_service_->StartTearDown();
  }

  ApplicationContextImpl::StartTearDown();
}

// MARK: - BraveApplicationContextImpl

brave_component_updater::BraveComponent::Delegate*
BraveApplicationContextImpl::brave_component_updater_delegate() {
  if (!brave_component_updater_delegate_) {
    brave_component_updater_delegate_ = std::make_unique<
        brave_component_updater::BraveComponentUpdaterDelegate>(
        GetComponentUpdateService(), GetLocalState(),
        std::string(GetApplicationLocaleStorage()->GetTag().tag_string()));
  }

  return brave_component_updater_delegate_.get();
}

brave_component_updater::LocalDataFilesService*
BraveApplicationContextImpl::local_data_files_service() {
  if (!local_data_files_service_) {
    local_data_files_service_ =
        brave_component_updater::LocalDataFilesServiceFactory(
            brave_component_updater_delegate());
  }
  return local_data_files_service_.get();
}

brave::URLSanitizerComponentInstaller*
BraveApplicationContextImpl::url_sanitizer_component_installer() {
  if (!url_sanitizer_component_installer_) {
    url_sanitizer_component_installer_ =
        std::make_unique<brave::URLSanitizerComponentInstaller>(
            local_data_files_service());
  }
  return url_sanitizer_component_installer_.get();
}

debounce::DebounceComponentInstaller*
BraveApplicationContextImpl::debounce_component_installer() {
  if (!debounce_component_installer_) {
    debounce_component_installer_ =
        std::make_unique<debounce::DebounceComponentInstaller>(
            local_data_files_service());
  }
  return debounce_component_installer_.get();
}

https_upgrade_exceptions::HttpsUpgradeExceptionsService*
BraveApplicationContextImpl::https_upgrade_exceptions_service() {
  if (!https_upgrade_exceptions_service_) {
    https_upgrade_exceptions_service_ =
        https_upgrade_exceptions::HttpsUpgradeExceptionsServiceFactory(
            local_data_files_service());
  }
  return https_upgrade_exceptions_service_.get();
}

sponsored_content::SponsoredContentService*
BraveApplicationContextImpl::sponsored_content_service() {
  if (!sponsored_content_service_) {
    sponsored_content_service_ =
        std::make_unique<sponsored_content::SponsoredContentService>(
            GetVariationsService(), GetComponentUpdateService());
  }
  return sponsored_content_service_.get();
}

brave::BraveReferralsService*
BraveApplicationContextImpl::brave_referrals_service() {
  if (!brave_referrals_service_) {
    brave_referrals_service_ = std::make_unique<brave::BraveReferralsService>(
        GetLocalState(), brave_stats::GetAPIKey(),
        brave_stats::GetPlatformIdentifier());
    brave_referrals_service_->set_delegate(
        std::make_unique<ReferralsServiceDelegateIOS>());
  }
  return brave_referrals_service_.get();
}

void BraveApplicationContextImpl::StartBraveServices() {
  // We need to Initialize the component installers
  // before calling Start on the local_data_files_service
  url_sanitizer_component_installer();
  debounce_component_installer();

  // eagerly initialize for component updater
  https_upgrade_exceptions_service();

  // Start the local data file service
  local_data_files_service()->Start();

  brave_referrals_service()->Start();

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  brave_wallet::WalletDataFilesInstaller::GetInstance().SetDelegate(
      std::make_unique<brave_wallet::WalletDataFilesInstallerDelegateImpl>());
#endif
}

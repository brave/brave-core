/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_shields/ad_block_subscription_download_manager_getter.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/self_deleting.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/download/background_download_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_key.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "components/keyed_service/core/simple_dependency_manager.h"
#include "components/keyed_service/core/simple_keyed_service_factory.h"

using brave_shields::AdBlockSubscriptionDownloadManager;

namespace {

class AdBlockSubscriptionDownloadManagerFactory
    : public SimpleKeyedServiceFactory {
 public:
  AdBlockSubscriptionDownloadManagerFactory(
      const AdBlockSubscriptionDownloadManagerFactory&) = delete;
  AdBlockSubscriptionDownloadManagerFactory& operator=(
      const AdBlockSubscriptionDownloadManagerFactory&) = delete;

  static AdBlockSubscriptionDownloadManagerFactory* GetInstance() {
    static base::NoDestructor<AdBlockSubscriptionDownloadManagerFactory>
        instance;
    return instance.get();
  }

  static AdBlockSubscriptionDownloadManager* GetForKey(SimpleFactoryKey* key) {
    return static_cast<AdBlockSubscriptionDownloadManager*>(
        GetInstance()->GetServiceForKey(key, true));
  }

 private:
  friend base::NoDestructor<AdBlockSubscriptionDownloadManagerFactory>;

  AdBlockSubscriptionDownloadManagerFactory()
      : SimpleKeyedServiceFactory("AdBlockSubscriptionDownloadManagerFactory",
                                  SimpleDependencyManager::GetInstance()) {
    DependsOn(BackgroundDownloadServiceFactory::GetInstance());
  }

  ~AdBlockSubscriptionDownloadManagerFactory() override = default;

  // SimpleKeyedServiceFactory overrides:
  std::unique_ptr<KeyedService> BuildServiceInstanceFor(
      SimpleFactoryKey* key) const override {
    return std::make_unique<AdBlockSubscriptionDownloadManager>(
        BackgroundDownloadServiceFactory::GetForKey(key),
        base::ThreadPool::CreateSequencedTaskRunner(
            {base::MayBlock(), base::TaskPriority::BEST_EFFORT}));
  }

  SimpleFactoryKey* GetKeyToUse(SimpleFactoryKey* key) const override {
    return key;
  }
};

AdBlockSubscriptionDownloadManager* MaybeGetDownloadManager() {
  auto* profile_manager = g_browser_process->profile_manager();
  auto* profile =
      profile_manager->GetProfileByPath(profile_manager->user_data_dir().Append(
          profile_manager->GetInitialProfileDir()));
  if (profile) {
    return AdBlockSubscriptionDownloadManagerFactory::GetInstance()->GetForKey(
        profile->GetProfileKey());
  }
  return nullptr;
}

// Allows the adblock component to retrieve a pointer to an
// AdBlockSubscriptionDownloadManager once it's available, and deletes itself
// on completion.
class AdBlockSubscriptionDownloadManagerGetterImpl
    : public ProfileManagerObserver,
      public base::SelfDeleting {
 public:
  AdBlockSubscriptionDownloadManagerGetterImpl(
      base::OnceCallback<void(AdBlockSubscriptionDownloadManager*)> callback,
      base::SelfDeletingPassKey key)
      : SelfDeleting(key), callback_(std::move(callback)) {
    profile_manager_observer_.Observe(g_browser_process->profile_manager());
  }

 private:
  ~AdBlockSubscriptionDownloadManagerGetterImpl() override = default;

  void OnProfileAdded(Profile* profile) override {
    if (auto* download_manager = MaybeGetDownloadManager()) {
      std::move(callback_).Run(download_manager);
      OnProfileManagerDestroying();
    }
  }

  void OnProfileManagerDestroying() override {
    profile_manager_observer_.Reset();
    delete this;
  }

  base::OnceCallback<void(AdBlockSubscriptionDownloadManager*)> callback_;
  base::ScopedObservation<ProfileManager, ProfileManagerObserver>
      profile_manager_observer_{this};
};

}  // namespace

// static
AdBlockSubscriptionDownloadManager::DownloadManagerGetter
AdBlockSubscriptionDownloadManagerGetter() {
  return base::BindOnce(
      [](base::OnceCallback<void(AdBlockSubscriptionDownloadManager*)>
             callback) {
        if (auto* download_manager = MaybeGetDownloadManager()) {
          std::move(callback).Run(download_manager);
          return;
        }
        // Self deletes when the download manager is retrieved.
        base::MakeSelfDeleting<AdBlockSubscriptionDownloadManagerGetterImpl>(
            std::move(callback));
      });
}

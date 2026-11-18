/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_REFERRALS_BROWSER_BRAVE_REFERRALS_SERVICE_H_
#define BRAVE_COMPONENTS_BRAVE_REFERRALS_BROWSER_BRAVE_REFERRALS_SERVICE_H_

#include <stdint.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "build/build_config.h"

#if BUILDFLAG(IS_ANDROID)
#include "brave/components/brave_referrals/browser/android_brave_referrer.h"
#endif

class PrefRegistrySimple;
class PrefService;

namespace net {
class HttpResponseHeaders;
}  // namespace net

namespace network {
namespace mojom {
class URLLoaderFactory;
}  // namespace mojom
class SimpleURLLoader;
}  // namespace network

namespace brave {

class BraveReferralsService {
 public:
  class Delegate {
   public:
    Delegate() = default;
    virtual ~Delegate() = default;

    virtual void OnInitialized() = 0;
#if !BUILDFLAG(IS_IOS)
    virtual base::FilePath GetUserDataDirectory() = 0;
#endif
    virtual network::mojom::URLLoaderFactory* GetURLLoaderFactory() = 0;

#if !BUILDFLAG(IS_ANDROID) && !BUILDFLAG(IS_IOS)
    virtual base::OnceCallback<base::Time()>
    GetFirstRunSentinelCreationTimeCallback() = 0;
#endif
  };

  BraveReferralsService(PrefService* pref_service,
                        const std::string& platform,
                        const std::string& api_key);
  BraveReferralsService(const BraveReferralsService&) = delete;
  BraveReferralsService& operator=(const BraveReferralsService&) = delete;
  ~BraveReferralsService();

  void set_delegate(std::unique_ptr<Delegate> delegate) {
    delegate_ = std::move(delegate);
  }

  void Start();
  void Stop();

  // Returns the referral promo code stored for this install, or an empty
  // string if none has been stored or it has since been deleted.
  std::string GetPromoCode() const;

#if BUILDFLAG(IS_IOS)
  // Supplies the promo code for this install. iOS has no promo code file, so
  // the embedder provides the code once it has been determined. The code is
  // ignored if the referral has already been initialized or an initialization
  // attempt is in progress. Does not require `Start()` to have been called.
  void SetPromoCode(const std::string& promo_code);
#endif

  using ReferralInitializedCallback =
      base::RepeatingCallback<void(const std::string& download_id)>;

  static void SetReferralInitializedCallbackForTesting(
      ReferralInitializedCallback* referral_initialized_callback);

#if !BUILDFLAG(IS_IOS)
  static void SetPromoFilePathForTesting(const base::FilePath& path);
#endif

  static bool IsDefaultReferralCode(const std::string& code);

#if BUILDFLAG(IS_ANDROID)
  // Invokes the private OnAndroidBraveReferrerReady(), standing in for the
  // real Play Install Referrer JNI callback, which unit tests can't trigger.
  void OnAndroidBraveReferrerReadyForTesting(const std::string& gbraid) {
    OnAndroidBraveReferrerReady(gbraid);
  }
#endif  // BUILDFLAG(IS_ANDROID)

  // Returns the interval to use for the periodic finalization checks timer for
  // a randomized draw of `random_seconds`, clamped to a non-zero minimum so
  // that the timer can never refire immediately and forever.
  static base::TimeDelta GetFinalizationChecksInterval(uint64_t random_seconds);

 private:
  void GetFirstRunTime();
  void SetFirstRunTime(const base::Time& first_run_timestamp);
  void PerformFinalizationChecks();
  bool ShouldInitializeReferral() const;
#if !BUILDFLAG(IS_IOS)
  base::FilePath GetPromoCodeFileName() const;
#endif
  void MaybeDeletePromoCodeFile() const;
  void MaybeCheckForReferralFinalization();
  void MaybeDeletePromoCodePref() const;
  void InitReferral();
  std::string BuildReferralInitPayload() const;
  std::string BuildReferralFinalizationCheckPayload() const;
  void CheckForReferralFinalization();

  // Invoked from RepeatingTimer when finalization checks timer
  // fires.
  void OnFinalizationChecksTimerFired();

  // Invoked from SimpleURLLoader after referral init load
  // completes.
  void OnReferralInitLoadComplete(std::optional<std::string> response_body);

  // Invoked from SimpleURLLoader after referral finalization check
  // load completes.
  void OnReferralFinalizationCheckLoadComplete(
      std::optional<std::string> response_body);

  // Invoked after reading contents of promo code file.
  void OnReadPromoCodeComplete(const std::string& promo_code);

#if BUILDFLAG(IS_ANDROID)
  enum class AndroidConversionEvent { kFirstOpen, kSecondOpen };

  void InitAndroidReferrer();
  // Reports a "first_open" conversion right away when a gbraid is captured,
  // and stashes the gbraid so MaybeReportAndroidConversion() can report
  // "second_open" on the next run.
  void OnAndroidBraveReferrerReady(const std::string& gbraid);
  // Reports the "second_open" conversion on the first run after the one that
  // captured the gbraid. The value is dropped either way, so this reports at
  // most once.
  void MaybeReportAndroidConversion();
  void ReportAndroidConversion(const std::string& gbraid,
                               AndroidConversionEvent event,
                               base::Time first_open_timestamp);
  std::string BuildConversionPayload(const std::string& gbraid,
                                     AndroidConversionEvent event,
                                     base::Time first_open_timestamp) const;
  void OnConversionLoadComplete(
      scoped_refptr<net::HttpResponseHeaders> headers);
  android_brave_referrer::BraveReferrer android_brave_referrer_;
  std::unique_ptr<network::SimpleURLLoader> conversion_loader_;
#endif  // BUILDFLAG(IS_ANDROID)

  bool initialized_ = false;
  base::Time first_run_timestamp_;
  scoped_refptr<base::SequencedTaskRunner> task_runner_;
  std::unique_ptr<network::SimpleURLLoader> referral_init_loader_;
  std::unique_ptr<network::SimpleURLLoader> referral_finalization_check_loader_;
  std::unique_ptr<base::OneShotTimer> initialization_timer_;
  std::unique_ptr<base::RepeatingTimer> finalization_checks_timer_;
  ReferralInitializedCallback referral_initialized_callback_;
  std::unique_ptr<Delegate> delegate_;
  raw_ptr<PrefService> pref_service_ = nullptr;
  const std::string api_key_;
  const std::string platform_;
  std::string promo_code_;

  base::WeakPtrFactory<BraveReferralsService> weak_factory_{this};
};

// Registers the preferences used by BraveReferralsService
void RegisterPrefsForBraveReferralsService(PrefRegistrySimple* registry);

// Registers obsolete preferences that are still read during migration.
void RegisterPrefsForBraveReferralsServiceForMigration(
    PrefRegistrySimple* registry);

// Migrates obsolete preferences to their current equivalents.
void MigrateObsoletePrefsForBraveReferralsService(PrefService* local_state);

}  // namespace brave

#endif  // BRAVE_COMPONENTS_BRAVE_REFERRALS_BROWSER_BRAVE_REFERRALS_SERVICE_H_

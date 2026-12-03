/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_REWARDS_CONTENT_REWARDS_SERVICE_IMPL_H_
#define BRAVE_COMPONENTS_BRAVE_REWARDS_CONTENT_REWARDS_SERVICE_IMPL_H_

#include <list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/timer/wall_clock_timer.h"
#include "base/values.h"
#include "brave/components/brave_rewards/content/diagnostic_log.h"
#include "brave/components/brave_rewards/content/rewards_p3a.h"
#include "brave/components/brave_rewards/content/rewards_service.h"
#include "brave/components/brave_rewards/core/mojom/rewards_database.mojom.h"
#include "brave/components/brave_rewards/core/mojom/rewards_engine.mojom.h"
#include "brave/components/brave_rewards/core/remote_worker.h"
#include "brave/components/brave_rewards/core/rewards_flags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/services/bat_rewards/public/interfaces/rewards_engine_factory.mojom.h"
#include "build/build_config.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/storage_partition.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "ui/gfx/image/image.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#endif

namespace base {
class SequencedTaskRunner;
}  // namespace base

namespace favicon {
class FaviconService;
}  // namespace favicon

namespace network {
class SimpleURLLoader;
}  // namespace network

namespace os_crypt_async {
class OSCryptAsync;
}  // namespace os_crypt_async

namespace brave_policy {
class PolicyInitializationWaiter;
}  // namespace brave_policy

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
namespace brave_wallet {
class BraveWalletService;
}
#endif

namespace brave_rewards {

class RewardsFlagBrowserTest;
class RewardsNotificationServiceImpl;

using GetDebugCallback = base::OnceCallback<void(bool)>;
using GetReconcileIntervalCallback = base::OnceCallback<void(int32_t)>;
using GetRetryIntervalCallback = base::OnceCallback<void(int32_t)>;
using GetTestResponseCallback = base::RepeatingCallback<void(
    const std::string& url,
    int32_t method,
    int* response_status_code,
    std::string* response,
    base::flat_map<std::string, std::string>* headers)>;

using StopEngineCallback = base::OnceCallback<void(mojom::Result)>;
using RequestImageCallback = base::RepeatingCallback<int(
    const GURL& url,
    base::OnceCallback<void(SkBitmap bitmap)>,
    const net::NetworkTrafficAnnotationTag& traffic_annotation)>;
using CancelImageRequestCallback = base::RepeatingCallback<void(int)>;
using BindEngineFactoryCallback = base::RepeatingCallback<void(
    mojo::PendingReceiver<mojom::RewardsEngineFactory>)>;
class RewardsServiceImpl final : public RewardsService,
                                 public mojom::RewardsEngineClient {
 public:
  RewardsServiceImpl(PrefService* prefs,
                     const base::FilePath& profile_path,
                     favicon::FaviconService* favicon_service,
                     os_crypt_async::OSCryptAsync* os_crypt,
                     std::unique_ptr<brave_policy::PolicyInitializationWaiter>
                         policy_initialization_waiter,
                     RequestImageCallback request_image_callback,
                     CancelImageRequestCallback cancel_image_request_callback,
                     content::StoragePartition* storage_partition
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
                     ,
                     brave_wallet::BraveWalletService* brave_wallet_service
#endif
  );

  RewardsServiceImpl(const RewardsServiceImpl&) = delete;
  RewardsServiceImpl& operator=(const RewardsServiceImpl&) = delete;
  ~RewardsServiceImpl() override;

  static std::string UrlMethodToRequestType(mojom::UrlMethod method);

  // KeyedService:
  void Shutdown() override;

  bool IsInitialized() override;

  void Init();

  void CreateRewardsWallet(const std::string& country,
                           CreateRewardsWalletCallback callback) override;

  void GetUserType(base::OnceCallback<void(mojom::UserType)> callback) override;

  bool IsTermsOfServiceUpdateRequired() override;

  void AcceptTermsOfServiceUpdate() override;

  std::string GetCountryCode() const override;

  void GetAvailableCountries(
      GetAvailableCountriesCallback callback) const override;

  void GetRewardsParameters(GetRewardsParametersCallback callback) override;

  void FetchUICards(FetchUICardsCallback callback) override;

  void GetActivityInfoList(const uint32_t start,
                           const uint32_t limit,
                           mojom::ActivityInfoFilterPtr filter,
                           GetPublisherInfoListCallback callback) override;

  void GetPublishersVisitedCount(
      base::OnceCallback<void(int)> callback) override;

  void GetExcludedList(GetPublisherInfoListCallback callback) override;

  void OnGetPublisherInfoList(GetPublisherInfoListCallback callback,
                              std::vector<mojom::PublisherInfoPtr> list);
  void GetReconcileStamp(GetReconcileStampCallback callback) override;
  void GetPublisherMinVisitTime(
      GetPublisherMinVisitTimeCallback callback) override;
  void GetPublisherMinVisits(GetPublisherMinVisitsCallback callback) override;
  void RestorePublishers() override;
  void GetBalanceReport(const uint32_t month,
                        const uint32_t year,
                        GetBalanceReportCallback callback) override;
  void NotifyPublisherPageVisit(mojom::VisitDataPtr visit_data) override;
  void NotifyPublisherPageVisit(uint64_t tab_id,
                                const std::string& url) override;
  void GetPublisherBanner(const std::string& publisher_id,
                          GetPublisherBannerCallback callback) override;
  void OnPublisherBanner(GetPublisherBannerCallback callback,
                         mojom::PublisherBannerPtr banner);
  void RemoveRecurringTip(const std::string& publisher_key) override;
  void GetRecurringTips(GetRecurringTipsCallback callback) override;
  void SetPublisherExclude(const std::string& publisher_key,
                           bool exclude) override;

  RewardsNotificationService* GetNotificationService() const override;
  void GetRewardsInternalsInfo(
      GetRewardsInternalsInfoCallback callback) override;
  void GetEnvironment(GetEnvironmentCallback callback) override;

  p3a::ConversionMonitor* GetP3AConversionMonitor() override;
  void OnRewardsPageShown() override;

  mojom::RewardsEngineOptionsPtr HandleFlags(const RewardsFlags& flags);

  void GetOneTimeTips(GetOneTimeTipsCallback callback) override;
  void RefreshPublisher(const std::string& publisher_key,
                        RefreshPublisherCallback callback) override;

  void OnSaveRecurringTip(OnTipCallback callback, mojom::Result result);

  void SaveRecurringTip(const std::string& publisher_key,
                        double amount,
                        OnTipCallback callback) override;

  void SendContribution(const std::string& publisher_id,
                        double amount,
                        bool set_monthly,
                        base::OnceCallback<void(bool)> callback) override;

  const RewardsNotificationService::RewardsNotificationsMap&
  GetAllNotifications() override;

  void IsPublisherRegistered(const std::string& publisher_id,
                             base::OnceCallback<void(bool)> callback) override;

  void GetPublisherInfo(const std::string& publisher_key,
                        GetPublisherInfoCallback callback) override;

  void GetPublisherPanelInfo(const std::string& publisher_key,
                             GetPublisherInfoCallback callback) override;

  void SavePublisherInfo(const uint64_t window_id,
                         mojom::PublisherInfoPtr publisher_info,
                         SavePublisherInfoCallback callback) override;

  void GetShareURL(const base::flat_map<std::string, std::string>& args,
                   GetShareURLCallback callback) override;

  void OnTip(const std::string& publisher_key,
             double amount,
             bool recurring,
             OnTipCallback callback) override;

  void SetPublisherMinVisitTime(int duration_in_seconds) const override;

  void FetchBalance(FetchBalanceCallback callback) override;

  void GetExternalWallet(GetExternalWalletCallback callback) override;

  std::string GetExternalWalletType() const override;

  std::vector<std::string> GetExternalWalletProviders() const override;

  void BeginExternalWalletLogin(
      const std::string& wallet_type,
      BeginExternalWalletLoginCallback callback) override;

  void ConnectExternalWallet(const std::string& path,
                             const std::string& query,
                             ConnectExternalWalletCallback) override;

  void ConnectExternalWallet(
      const std::string& provider,
      const base::flat_map<std::string, std::string>& args,
      ConnectExternalWalletCallback callback) override;

  void GetAllContributions(GetAllContributionsCallback callback) override;

  void GetEventLogs(GetEventLogsCallback callback) override;

  void StopEngine(StopEngineCallback callback);

  void CompleteReset(SuccessCallback callback) override;

  void EncryptString(const std::string& value,
                     EncryptStringCallback callback) override;

  void DecryptString(const std::string& value,
                     DecryptStringCallback callback) override;

  void GetRewardsWallet(GetRewardsWalletCallback callback) override;

  base::WeakPtr<RewardsServiceImpl> AsWeakPtr();

  // Testing methods
  void SetEngineEnvForTesting();
  void PrepareEngineEnvForTesting(mojom::RewardsEngineOptions& options);
  void StartContributionsForTesting();
  void ForTestingSetTestResponseCallback(
      const GetTestResponseCallback& callback);
  void SetBindEngineFactoryCallbackForTesting(
      BindEngineFactoryCallback callback);
  void StartProcessForTesting(base::OnceClosure callback);

 private:
  friend class RewardsFlagBrowserTest;
  using SimpleURLLoaderList =
      std::list<std::unique_ptr<network::SimpleURLLoader>>;
  using StartEngineCallback = base::OnceCallback<void(bool)>;

  enum class ServiceState {
    kActive,
    kResetting,
    kShutdown,
  };

  // Owns the per-run utility process resources and manages the
  // Starting -> Running -> Stopping lifecycle for a single engine instance.
  class EngineSession {
   public:
    using OnInitializedCallback = base::OnceClosure;
    using OnStoppedCallback = base::OnceCallback<void(mojom::Result, bool)>;

    EngineSession(mojom::RewardsEngineClient* client,
                  scoped_refptr<base::SequencedTaskRunner> file_task_runner,
                  const base::FilePath& publisher_info_db_path,
                  const base::FilePath& creator_prefix_store_path,
                  BindEngineFactoryCallback bind_engine_factory,
                  CancelImageRequestCallback cancel_image_request_callback,
                  OnInitializedCallback on_initialized,
                  OnStoppedCallback on_stopped);
    EngineSession(const EngineSession&) = delete;
    EngineSession& operator=(const EngineSession&) = delete;
    ~EngineSession();

    // Launches and initializes the engine process.
    void Start(mojom::RewardsEngineOptionsPtr options);

    // Registers a callback to run when initialization completes or fails.
    void AddStartCallback(StartEngineCallback callback);

    // Initiates a graceful engine shutdown or joins an in-flight stop.
    void Stop(StopEngineCallback callback);

    // Resets all per-run resources and flushes any pending start/stop
    // callbacks.
    void TearDown(mojom::Result stop_result);

    // Returns whether the session is starting or running.
    bool IsConnected() const;

    // Returns whether the engine has initialized and is not stopping.
    bool IsRunning() const;

    // Returns the underlying RewardsEngine Mojo interface.
    mojom::RewardsEngine* engine() const { return engine_.get(); }

    // Returns the per-run database remote worker.
    RemoteWorker<mojom::RewardsDatabase>& rewards_database() {
      return rewards_database_;
    }

    // Returns the per-run creator prefix store remote worker.
    RemoteWorker<mojom::HashPrefixStore>& creator_prefix_store() {
      return creator_prefix_store_;
    }

    // Returns the active URL loaders owned by this session.
    SimpleURLLoaderList& url_loaders() { return url_loaders_; }

    // Returns the active media fetchers owned by this session.
    std::map<std::string, int>& current_media_fetchers() {
      return current_media_fetchers_;
    }

    // Returns the daily P3A report timer for this session.
    base::WallClockTimer& p3a_daily_timer() { return p3a_daily_timer_; }

    // Returns the delayed tip P3A report timer for this session.
    base::OneShotTimer& p3a_tip_report_timer() { return p3a_tip_report_timer_; }

   private:
    enum class State {
      kStarting,
      kRunning,
      kStopping,
    };

    void ResetResources();
    void OnEngineCreated();
    void OnEngineInitialized(mojom::Result result);
    void OnEngineStopped(mojom::Result result);
    void OnDisconnected();

    State state_ = State::kStarting;
    const base::FilePath publisher_info_db_path_;
    const base::FilePath creator_prefix_store_path_;
    const BindEngineFactoryCallback bind_engine_factory_;
    const CancelImageRequestCallback cancel_image_request_callback_;
    OnInitializedCallback on_initialized_;
    OnStoppedCallback on_stopped_;

    mojo::AssociatedRemote<mojom::RewardsEngine> engine_;
    mojo::AssociatedReceiver<mojom::RewardsEngineClient> receiver_;
    mojo::Remote<mojom::RewardsEngineFactory> engine_factory_;
    RemoteWorker<mojom::RewardsDatabase> rewards_database_;
    RemoteWorker<mojom::HashPrefixStore> creator_prefix_store_;
    SimpleURLLoaderList url_loaders_;
    std::map<std::string, int> current_media_fetchers_;
    std::vector<StartEngineCallback> start_callbacks_;
    std::vector<StopEngineCallback> stop_callbacks_;
    base::WallClockTimer p3a_daily_timer_;
    base::OneShotTimer p3a_tip_report_timer_;

    base::WeakPtrFactory<EngineSession> weak_ptr_factory_{this};
  };

  mojom::RewardsEngine* engine() const;

  void InitPrefChangeRegistrar();

  void OnPreferenceChanged(const std::string& key);

  void CheckPreferences();

  void StartEngineProcessIfNecessary();

  void StartEngineProcess(StartEngineCallback callback);

  void DestroySession(mojom::Result stop_result);

  void OnSessionStopped(mojom::Result result, bool unexpected_disconnect);

  void OnEngineStoppedForReset(mojom::Result result);

  void StartResetCleanup();

  void OnDiagnosticLogDeletedForCompleteReset(bool success);

  void OnRestorePublishers(const mojom::Result result);

  void OnRecurringTip(const mojom::Result result);

  void OnContributionSent(bool set_monthly,
                          base::OnceCallback<void(bool)> callback,
                          bool success);

  void OnURLLoaderComplete(SimpleURLLoaderList::iterator url_loader_it,
                           LoadURLCallback callback,
                           std::optional<std::string> response_body);

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  void OnGetSPLTokenAccountBalance(
      GetSPLTokenAccountBalanceCallback callback,
      const std::string& amount,
      uint8_t decimals,
      const std::string& amount_string,
      brave_wallet::mojom::SolanaProviderError error,
      const std::string& error_message);
#endif

  void ShowNotificationTipsPaid();

  void OnSetPublisherExclude(const std::string& publisher_key,
                             const bool exclude,
                             const mojom::Result result);

  void OnEngineInitialized();

  void OnExternalWalletLoginStarted(BeginExternalWalletLoginCallback callback,
                                    mojom::ExternalWalletLoginParamsPtr params);

  // mojom::RewardsEngineClient
  void OnReconcileComplete(mojom::Result result,
                           mojom::ContributionInfoPtr contribution) override;
  void LoadURL(mojom::UrlRequestPtr request, LoadURLCallback callback) override;
  void GetSPLTokenAccountBalance(
      const std::string& solana_address,
      const std::string& token_mint_address,
      GetSPLTokenAccountBalanceCallback callback) override;
  void SetPublisherMinVisits(int visits) const override;
  void OnPanelPublisherInfo(mojom::Result result,
                            mojom::PublisherInfoPtr info,
                            uint64_t tab_id) override;
  void FetchFavIcon(const std::string& url,
                    const std::string& favicon_key,
                    FetchFavIconCallback callback) override;
  void OnFetchFavIconCompleted(FetchFavIconCallback callback,
                               const std::string& favicon_key,
                               const GURL& url,
                               SkBitmap image);
  void OnSetOnDemandFaviconComplete(const std::string& favicon_url,
                                    FetchFavIconCallback callback,
                                    bool success);

  void WriteDiagnosticLog(const std::string& file,
                          const int line,
                          const int verbose_level,
                          const std::string& message) override;

  void OnDiagnosticLogWritten(const bool success);

  void LoadDiagnosticLog(const int num_lines,
                         LoadDiagnosticLogCallback callback) override;

  void OnDiagnosticLogLoaded(LoadDiagnosticLogCallback callback,
                             const std::string& value);

  void ClearDiagnosticLog(ClearDiagnosticLogCallback callback) override;

  void Log(const std::string& file,
           int32_t line,
           int32_t verbose_level,
           const std::string& message) override;

  void GetUserPreferenceValue(const std::string& path,
                              GetUserPreferenceValueCallback callback) override;

  void SetUserPreferenceValue(const std::string& path,
                              base::Value value,
                              SetUserPreferenceValueCallback callback) override;

  void ClearUserPreferenceValue(
      const std::string& path,
      ClearUserPreferenceValueCallback callback) override;

  void PublisherListNormalized(
      std::vector<mojom::PublisherInfoPtr> list) override;

  void OnPublisherRegistryUpdated() override;
  void OnPublisherUpdated(const std::string& publisher_id) override;

  void ShowNotification(const std::string& type,
                        const std::vector<std::string>& args,
                        ShowNotificationCallback callback) override;

  void ReconcileStampReset() override;

  void RunDBTransaction(mojom::DBTransactionPtr transaction,
                        RunDBTransactionCallback callback) override;

  void UpdateCreatorPrefixStore(
      mojom::HashPrefixDataPtr prefix_data,
      UpdateCreatorPrefixStoreCallback callback) override;

  void CreatorPrefixStoreContains(
      const std::string& value,
      CreatorPrefixStoreContainsCallback callback) override;

  void ClearAllNotifications() override;

  void ExternalWalletConnected() override;

  void ExternalWalletLoggedOut() override;

  void ExternalWalletReconnected() override;

  void ExternalWalletDisconnected() override;

  void DeleteLog(DeleteLogCallback callback) override;

  // end mojom::RewardsEngineClient

  void OnRefreshPublisher(RefreshPublisherCallback callback,
                          const std::string& publisher_key,
                          mojom::PublisherStatus status);

  bool Connected() const;

  void RecordBackendP3AStats(bool delay_report = false);
  void OnP3ADailyTimer();

  void OnRecordBackendP3AExternalWallet(bool delay_report,
                                        mojom::ExternalWalletPtr wallet);
  void GetAllContributionsForP3A();
  void OnRecordBackendP3AStatsContributions(
      std::vector<mojom::ContributionInfoPtr> list);
  void OnRecordBackendP3AStatsRecurringTips(
      std::vector<mojom::PublisherInfoPtr> list);

  void OnGetBalanceReport(GetBalanceReportCallback callback,
                          const mojom::Result result,
                          mojom::BalanceReportInfoPtr report);

  void OnFilesDeletedForCompleteReset(const bool success);

  void OnDiagnosticLogDeleted(DeleteLogCallback callback, bool success);

  bool IsBitFlyerCountry() const;

  bool IsValidWalletType(const std::string& wallet_type) const;

  static void OnGetRewardsParameters(GetRewardsParametersCallback,
                                     mojom::RewardsParametersPtr);

  mojom::Environment GetDefaultServerEnvironment();

#if BUILDFLAG(IS_ANDROID)
  mojom::Environment GetDefaultServerEnvironmentForAndroid();
#endif
  raw_ptr<PrefService> prefs_;  // NOT OWNED
  raw_ptr<favicon::FaviconService, DanglingUntriaged> favicon_service_;
  raw_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
  const RequestImageCallback request_image_callback_;
  const CancelImageRequestCallback cancel_image_request_callback_;
  raw_ptr<content::StoragePartition> storage_partition_;  // NOT OWNED
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  raw_ptr<brave_wallet::BraveWalletService> brave_wallet_service_ = nullptr;
#endif
  const scoped_refptr<base::SequencedTaskRunner> file_task_runner_;
  const scoped_refptr<base::SequencedTaskRunner> json_sanitizer_task_runner_;

  const base::FilePath legacy_state_path_;
  const base::FilePath publisher_state_path_;
  const base::FilePath publisher_info_db_path_;
  const base::FilePath publisher_list_path_;
  const base::FilePath creator_prefix_store_path_;

  std::unique_ptr<DiagnosticLog> diagnostic_log_;
  std::unique_ptr<RewardsNotificationServiceImpl> notification_service_;
  std::unique_ptr<RewardsServiceObserver> extension_observer_;

  PrefChangeRegistrar profile_pref_change_registrar_;
  std::unique_ptr<brave_policy::PolicyInitializationWaiter>
      policy_initialization_waiter_;

  ServiceState service_state_ = ServiceState::kActive;
  std::unique_ptr<EngineSession> engine_session_;
  base::OneShotTimer restart_timer_;
  bool engine_for_testing_ = false;
  int persist_log_level_ = 0;
  std::vector<SuccessCallback> complete_reset_callbacks_;

  GetTestResponseCallback test_response_callback_;
  BindEngineFactoryCallback bind_engine_factory_;
  p3a::ConversionMonitor conversion_monitor_;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<RewardsServiceImpl> weak_ptr_factory_{this};
};

}  // namespace brave_rewards

#endif  // BRAVE_COMPONENTS_BRAVE_REWARDS_CONTENT_REWARDS_SERVICE_IMPL_H_

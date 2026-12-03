/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_rewards/content/rewards_service_impl.h"

#include <stdint.h>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/barrier_closure.h"
#include "base/check.h"
#include "base/containers/fixed_flat_set.h"
#include "base/feature_list.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/notreached.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "brave/components/api_request_helper/api_request_helper.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_domains/urls.h"
#include "brave/components/brave_policy/policy_initialization_waiter.h"
#include "brave/components/brave_rewards/content/diagnostic_log.h"
#include "brave/components/brave_rewards/content/logging.h"
#include "brave/components/brave_rewards/content/rewards_notification_service.h"
#include "brave/components/brave_rewards/content/rewards_notification_service_impl.h"
#include "brave/components/brave_rewards/content/rewards_p3a.h"
#include "brave/components/brave_rewards/content/rewards_service_observer.h"
#include "brave/components/brave_rewards/content/service_sandbox_type.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/engine/global_constants.h"
#include "brave/components/brave_rewards/core/engine/hash_prefix_store.h"
#include "brave/components/brave_rewards/core/engine/parameters/rewards_parameters_provider.h"
#include "brave/components/brave_rewards/core/engine/rewards_database.h"
#include "brave/components/brave_rewards/core/features.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/components/brave_rewards/core/publisher_utils.h"
#include "brave/components/brave_rewards/core/rewards_util.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "components/country_codes/country_codes.h"
#include "components/favicon/core/favicon_service.h"
#include "components/grit/brave_components_strings.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/prefs/pref_service.h"
#include "components/regional_capabilities/regional_capabilities_prefs.h"
#include "content/public/browser/service_process_host.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/url_data_source.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "net/base/url_util.h"
#include "net/cookies/canonical_cookie.h"
#include "net/cookies/cookie_util.h"
#include "net/http/http_status_code.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/icu/source/common/unicode/locid.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/gfx/image/image.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#endif

namespace brave_rewards {

static const unsigned int kRetriesCountOnNetworkChange = 1;

namespace {

constexpr int kDiagnosticLogMaxVerboseLevel = 6;
constexpr int kDiagnosticLogKeepNumLines = 20000;
constexpr int kDiagnosticLogMaxFileSize = 10 * (1024 * 1024);
constexpr char pref_prefix[] = "brave.rewards";
constexpr base::TimeDelta kP3AMonthlyReportingPeriod = base::Days(30);
constexpr base::TimeDelta kP3ATipReportDelay = base::Seconds(30);
constexpr base::TimeDelta kP3ADailyReportInterval = base::Days(1);
constexpr auto kBitflyerCountries = base::MakeFixedFlatSet<std::string_view>({
    "JP"  // ID: 19024
});

bool DeleteFilesOnFileTaskRunner(
    const std::vector<base::FilePath>& file_paths) {
  bool result = true;

  for (const auto& file_path : file_paths) {
    if (!base::DeletePathRecursively(file_path)) {
      result = false;
    }
  }

  return result;
}

time_t GetCurrentTimestamp() {
  return base::Time::NowFromSystemTime().ToTimeT();
}

net::NetworkTrafficAnnotationTag
GetNetworkTrafficAnnotationTagForFaviconFetch() {
  return net::DefineNetworkTrafficAnnotation("brave_rewards_favicon_fetcher",
                                             R"(
      semantics {
        sender:
          "Brave Rewards Media Fetcher"
        description:
          "Fetches favicon for media publishers in Rewards."
        trigger:
          "User visits a media publisher content."
        data: "Favicon for media publisher."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting:
          "This feature cannot be disabled by settings."
        policy_exception_justification:
          "Not implemented."
      })");
}

net::NetworkTrafficAnnotationTag GetNetworkTrafficAnnotationTagForURLLoad() {
  return net::DefineNetworkTrafficAnnotation("rewards_service_impl", R"(
      semantics {
        sender: "Brave Rewards service"
        description:
          "This service lets users anonymously support the sites they visit by "
          "tallying the attention spent on visited sites and dividing up a "
          "monthly BAT contribution."
        trigger:
          "User-initiated for direct tipping or on a set interval while Brave "
          "is running for monthly contributions."
        data:
          "Publisher and contribution data."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting:
          "You can enable or disable this feature via the BAT icon in the URL "
          "bar or by visiting brave://rewards/."
        policy_exception_justification:
          "Not implemented."
      })");
}

std::vector<std::string> GetISOCountries() {
  std::vector<std::string> countries;
  for (const char* const* country_pointer = icu::Locale::getISOCountries();
       *country_pointer; UNSAFE_TODO(++country_pointer)) {
    countries.emplace_back(*country_pointer);
  }
  return countries;
}

mojom::RewardsParametersPtr RewardsParametersFromPrefs(PrefService& prefs) {
  auto params = internal::RewardsParametersProvider::DictToParameters(
      prefs.GetDict(prefs::kParameters));
  if (params) {
    return params;
  }
  return mojom::RewardsParameters::New();
}

template <typename Callback, typename... Args>
void DeferCallback(base::Location location, Callback callback, Args&&... args) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      location,
      base::BindOnce(std::move(callback), std::forward<Args>(args)...));
}

template <typename Callback, typename... Args>
void RunCallbacks(std::vector<Callback>& callbacks, const Args&... args) {
  for (auto& callback : std::exchange(callbacks, {})) {
    std::move(callback).Run(args...);
  }
}

}  // namespace

// Read comment about file paths at src/base/files/file_path.h
using CharType = base::FilePath::CharType;
static constexpr CharType kCreatorPrefixStore[] =
    FILE_PATH_LITERAL("RewardsCreators.db");
static constexpr CharType kDiagnosticLogPath[] =
    FILE_PATH_LITERAL("Rewards.log");
static constexpr CharType kPublisher_info_db[] =
    FILE_PATH_LITERAL("publisher_info_db");

RewardsServiceImpl::EngineSession::EngineSession(
    mojom::RewardsEngineClient* client,
    scoped_refptr<base::SequencedTaskRunner> file_task_runner,
    const base::FilePath& publisher_info_db_path,
    const base::FilePath& creator_prefix_store_path,
    BindEngineFactoryCallback bind_engine_factory,
    CancelImageRequestCallback cancel_image_request_callback,
    OnInitializedCallback on_initialized,
    OnStoppedCallback on_stopped)
    : publisher_info_db_path_(publisher_info_db_path),
      creator_prefix_store_path_(creator_prefix_store_path),
      bind_engine_factory_(std::move(bind_engine_factory)),
      cancel_image_request_callback_(std::move(cancel_image_request_callback)),
      on_initialized_(std::move(on_initialized)),
      on_stopped_(std::move(on_stopped)),
      receiver_(client),
      rewards_database_(file_task_runner),
      creator_prefix_store_(std::move(file_task_runner)) {}

RewardsServiceImpl::EngineSession::~EngineSession() {
  ResetResources();
}

void RewardsServiceImpl::EngineSession::Start(
    mojom::RewardsEngineOptionsPtr options) {
  rewards_database_.BindRemote<internal::RewardsDatabase>(
      publisher_info_db_path_);
  creator_prefix_store_.BindRemote<internal::HashPrefixStore>(
      creator_prefix_store_path_);

  bind_engine_factory_.Run(engine_factory_.BindNewPipeAndPassReceiver());
  engine_factory_.set_disconnect_handler(base::BindOnce(
      &EngineSession::OnDisconnected, weak_ptr_factory_.GetWeakPtr()));

  engine_factory_->CreateRewardsEngine(
      engine_.BindNewEndpointAndPassReceiver(),
      receiver_.BindNewEndpointAndPassRemote(), std::move(options),
      base::BindOnce(&EngineSession::OnEngineCreated,
                     weak_ptr_factory_.GetWeakPtr()));
}

void RewardsServiceImpl::EngineSession::AddStartCallback(
    StartEngineCallback callback) {
  switch (state_) {
    case State::kStarting:
      start_callbacks_.push_back(std::move(callback));
      return;
    case State::kRunning:
      DeferCallback(FROM_HERE, std::move(callback), true);
      return;
    case State::kStopping:
      DeferCallback(FROM_HERE, std::move(callback), false);
      return;
  }
}

void RewardsServiceImpl::EngineSession::Stop(StopEngineCallback callback) {
  stop_callbacks_.push_back(std::move(callback));
  if (state_ == State::kStopping) {
    return;
  }

  state_ = State::kStopping;
  p3a_daily_timer_.Stop();
  p3a_tip_report_timer_.Stop();

  auto start_callbacks = std::exchange(start_callbacks_, {});
  engine_->Shutdown(base::BindOnce(&EngineSession::OnEngineStopped,
                                   weak_ptr_factory_.GetWeakPtr()));
  RunCallbacks(start_callbacks, false);
}

void RewardsServiceImpl::EngineSession::TearDown(mojom::Result stop_result) {
  auto start_callbacks = std::exchange(start_callbacks_, {});
  auto stop_callbacks = std::exchange(stop_callbacks_, {});
  weak_ptr_factory_.InvalidateWeakPtrs();
  on_initialized_.Reset();
  on_stopped_.Reset();
  ResetResources();

  RunCallbacks(start_callbacks, false);
  RunCallbacks(stop_callbacks, stop_result);
}

bool RewardsServiceImpl::EngineSession::IsConnected() const {
  return state_ == State::kStarting || state_ == State::kRunning;
}

bool RewardsServiceImpl::EngineSession::IsRunning() const {
  return state_ == State::kRunning;
}

void RewardsServiceImpl::EngineSession::ResetResources() {
  p3a_daily_timer_.Stop();
  p3a_tip_report_timer_.Stop();
  receiver_.reset();
  engine_factory_.reset();
  url_loaders_.clear();
  rewards_database_.reset();
  creator_prefix_store_.reset();

  auto media_fetchers = std::exchange(current_media_fetchers_, {});
  if (!cancel_image_request_callback_.is_null()) {
    for (const auto& mapping : media_fetchers) {
      cancel_image_request_callback_.Run(mapping.second);
    }
  }

  engine_.reset();
}

void RewardsServiceImpl::EngineSession::OnEngineCreated() {
  if (state_ != State::kStarting) {
    return;
  }

  engine_->Initialize(base::BindOnce(&EngineSession::OnEngineInitialized,
                                     weak_ptr_factory_.GetWeakPtr()));
}

void RewardsServiceImpl::EngineSession::OnEngineInitialized(
    mojom::Result result) {
  if (state_ != State::kStarting) {
    return;
  }

  state_ = State::kRunning;
  auto weak = weak_ptr_factory_.GetWeakPtr();
  if (on_initialized_) {
    std::move(on_initialized_).Run();
  }
  if (weak && state_ == State::kRunning) {
    RunCallbacks(start_callbacks_, true);
  }
}

void RewardsServiceImpl::EngineSession::OnEngineStopped(mojom::Result result) {
  if (state_ != State::kStopping) {
    return;
  }

  if (on_stopped_) {
    std::move(on_stopped_).Run(result, /*unexpected_disconnect=*/false);
  }
}

void RewardsServiceImpl::EngineSession::OnDisconnected() {
  const bool unexpected_disconnect = state_ != State::kStopping;
  if (on_stopped_) {
    std::move(on_stopped_).Run(mojom::Result::FAILED, unexpected_disconnect);
  }
}

mojom::RewardsEngine* RewardsServiceImpl::engine() const {
  CHECK(engine_session_);
  return engine_session_->engine();
}

RewardsServiceImpl::RewardsServiceImpl(
    PrefService* prefs,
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
    )
    : prefs_(prefs),
      favicon_service_(favicon_service),
      os_crypt_(os_crypt),
      request_image_callback_(request_image_callback),
      cancel_image_request_callback_(cancel_image_request_callback),
      storage_partition_(storage_partition),
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
      brave_wallet_service_(brave_wallet_service),
#endif
      file_task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN})),
      json_sanitizer_task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT})),
      publisher_info_db_path_(profile_path.Append(kPublisher_info_db)),
      creator_prefix_store_path_(profile_path.Append(kCreatorPrefixStore)),
      diagnostic_log_(new DiagnosticLog(profile_path.Append(kDiagnosticLogPath),
                                        kDiagnosticLogMaxFileSize,
                                        kDiagnosticLogKeepNumLines)),
      notification_service_(new RewardsNotificationServiceImpl(prefs)),
      policy_initialization_waiter_(std::move(policy_initialization_waiter)),
      conversion_monitor_(prefs) {
  CHECK(policy_initialization_waiter_);

  bind_engine_factory_ = base::BindRepeating(
      [](mojo::PendingReceiver<mojom::RewardsEngineFactory> pending_receiver) {
        content::ServiceProcessHost::Launch(
            std::move(pending_receiver),
            content::ServiceProcessHost::Options()
                .WithDisplayName(IDS_UTILITY_PROCESS_REWARDS_NAME)
                .Pass());
      });

  if (base::FeatureList::IsEnabled(features::kVerboseLoggingFeature)) {
    persist_log_level_ = kDiagnosticLogMaxVerboseLevel;
  }
}

RewardsServiceImpl::~RewardsServiceImpl() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

void RewardsServiceImpl::OnSessionStopped(mojom::Result result,
                                          bool unexpected_disconnect) {
  if (!unexpected_disconnect) {
    BLOG_IF(1, result != mojom::Result::OK,
            "Rewards process was not shut down successfully");
  }

  DestroySession(result);
  BLOG(1, "Successfully reset rewards service");

  if (!unexpected_disconnect) {
    BLOG(1, "Successfully shutdown rewards process");
    return;
  }

  if (service_state_ != ServiceState::kActive || engine_session_) {
    return;
  }

  BLOG(0, "Restarting engine process after disconnect");

  restart_timer_.Start(
      FROM_HERE, base::Seconds(10),
      base::BindOnce(&RewardsServiceImpl::StartEngineProcessIfNecessary,
                     AsWeakPtr()));
}

bool RewardsServiceImpl::IsInitialized() {
  return engine_session_ && engine_session_->IsRunning();
}

void RewardsServiceImpl::Init() {
  AddObserver(notification_service_.get());
  InitPrefChangeRegistrar();

  // Defer the boot-time engine-start gate until the policy bundle has been
  // merged into the managed pref store, so that `BraveRewardsDisabled` (which
  // writes `prefs::kDisabledByPolicy`) is visible when the gate evaluates.
  policy_initialization_waiter_->Wait(
      base::BindOnce(&RewardsServiceImpl::CheckPreferences, AsWeakPtr()));
}

void RewardsServiceImpl::InitPrefChangeRegistrar() {
  profile_pref_change_registrar_.Init(prefs_);
  profile_pref_change_registrar_.Add(
      prefs::kParameters,
      base::BindRepeating(&RewardsServiceImpl::OnPreferenceChanged,
                          base::Unretained(this)));

#if BUILDFLAG(ENABLE_BRAVE_ADS)
  profile_pref_change_registrar_.Add(
      brave_ads::prefs::kNotificationsEnabled,
      base::BindRepeating(&RewardsServiceImpl::OnPreferenceChanged,
                          base::Unretained(this)));
  profile_pref_change_registrar_.Add(
      brave_ads::prefs::kSponsoredEnabled,
      base::BindRepeating(&RewardsServiceImpl::OnPreferenceChanged,
                          base::Unretained(this)));
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)
}

void RewardsServiceImpl::OnPreferenceChanged(const std::string& key) {
  if (key == prefs::kParameters) {
    // Set the user's current ToS version if not already set.
    if (prefs_->GetUserPrefValue(prefs::kEnabled) &&
        !prefs_->GetInteger(prefs::kTosVersion)) {
      if (auto params = RewardsParametersFromPrefs(*prefs_)) {
        prefs_->SetInteger(prefs::kTosVersion, params->tos_version);
      }
    }
  }

#if BUILDFLAG(ENABLE_BRAVE_ADS)
  if (key == brave_ads::prefs::kSponsoredEnabled ||
      key == brave_ads::prefs::kNotificationsEnabled) {
    p3a::RecordAdTypesEnabled(prefs_);
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)
}

void RewardsServiceImpl::CheckPreferences() {
  // Re-check support after `policy_initialization_waiter_` fires; managed
  // `prefs::kDisabledByPolicy` may not have been visible when the factory ran
  // its `IsSupported` gate.
  if (!IsSupported(prefs_)) {
    return;
  }

  p3a::RecordAdTypesEnabled(prefs_);
  conversion_monitor_.Start();

#if BUILDFLAG(ENABLE_BRAVE_ADS)
  if (prefs_->GetBoolean(brave_ads::prefs::kNotificationsEnabled)) {
    // If the user has enabled Ads, but the "enabled" pref is missing, set the
    // "enabled" pref to true.
    if (!prefs_->GetUserPrefValue(prefs::kEnabled)) {
      prefs_->SetBoolean(prefs::kEnabled, true);
    }
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

  if (prefs_->GetUserPrefValue(prefs::kEnabled)) {
    // If the "enabled" pref is set, then start the background Rewards
    // utility process.
    StartEngineProcessIfNecessary();
  }
}

void RewardsServiceImpl::StartEngineProcessIfNecessary() {
  if (service_state_ != ServiceState::kActive) {
    return;
  }

  if (engine_session_) {
    BLOG_IF(1, engine_session_->IsConnected(),
            "Engine process is already running");
    return;
  }

  restart_timer_.Stop();
  BLOG(1, "Starting engine process");

  auto options = HandleFlags(RewardsFlags::ForCurrentProcess());
  PrepareEngineEnvForTesting(*options);

  engine_session_ = std::make_unique<EngineSession>(
      this, file_task_runner_, publisher_info_db_path_,
      creator_prefix_store_path_, bind_engine_factory_,
      cancel_image_request_callback_,
      base::BindOnce(&RewardsServiceImpl::OnEngineInitialized, AsWeakPtr()),
      base::BindOnce(&RewardsServiceImpl::OnSessionStopped, AsWeakPtr()));
  engine_session_->Start(std::move(options));
}

void RewardsServiceImpl::StartEngineProcess(StartEngineCallback callback) {
  if (service_state_ != ServiceState::kActive) {
    return DeferCallback(FROM_HERE, std::move(callback), false);
  }

  if (!engine_session_) {
    StartEngineProcessIfNecessary();
  }
  engine_session_->AddStartCallback(std::move(callback));
}

void RewardsServiceImpl::CreateRewardsWallet(
    const std::string& country,
    CreateRewardsWalletCallback callback) {
  using mojom::CreateRewardsWalletResult;

  auto on_start = [](base::WeakPtr<RewardsServiceImpl> self,
                     std::string country, CreateRewardsWalletCallback callback,
                     bool started) {
    if (!self || !started || !self->IsInitialized()) {
      std::move(callback).Run(CreateRewardsWalletResult::kUnexpected);
      return;
    }

    auto on_created = [](base::WeakPtr<RewardsServiceImpl> self,
                         std::string country,
                         CreateRewardsWalletCallback callback,
                         CreateRewardsWalletResult result) {
      if (!self || !self->IsInitialized()) {
        std::move(callback).Run(CreateRewardsWalletResult::kUnexpected);
        return;
      }

      // If the server responds with `kGeoCountryAlreadyDeclared`,
      // optimistically assume that the user has already declared their
      // country correctly and save `country` in preferences.
      if (result != CreateRewardsWalletResult::kSuccess &&
          result != CreateRewardsWalletResult::kGeoCountryAlreadyDeclared) {
        std::move(callback).Run(result);
        return;
      }

      self->prefs_->SetString(prefs::kDeclaredGeo, country);

      // Record in which environment the wallet was created (for display on the
      // rewards internals page).
      auto on_get_environment = [](base::WeakPtr<RewardsServiceImpl> self,
                                   mojom::Environment environment) {
        if (self) {
          self->prefs_->SetInteger(prefs::kWalletCreationEnvironment,
                                   static_cast<int>(environment));
        }
      };

      self->GetEnvironment(base::BindOnce(on_get_environment, self));

      // After successfully creating a Rewards wallet for the first time,
      // automatically enable Ads.
      if (!self->prefs_->GetBoolean(prefs::kEnabled)) {
        self->prefs_->SetBoolean(prefs::kEnabled, true);
        self->prefs_->SetString(prefs::kUserVersion,
                                prefs::kCurrentUserVersion);
#if BUILDFLAG(ENABLE_BRAVE_ADS)
        self->prefs_->SetBoolean(brave_ads::prefs::kNotificationsEnabled, true);
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)
      }

      // Set the user's current ToS version.
      self->prefs_->SetInteger(
          prefs::kTosVersion,
          RewardsParametersFromPrefs(*(self->prefs_))->tos_version);

      // Notify observers that the Rewards wallet has been created.
      for (auto& observer : self->observers_) {
        observer.OnRewardsWalletCreated();
      }

      self->conversion_monitor_.RecordRewardsEnable();
      p3a::RecordAdTypesEnabled(self->prefs_);

      std::move(callback).Run(CreateRewardsWalletResult::kSuccess);
    };

    auto wrapped_callback = mojo::WrapCallbackWithDefaultInvokeIfNotRun(
        std::move(callback), CreateRewardsWalletResult::kUnexpected);
    self->engine()->CreateRewardsWallet(
        country,
        base::BindOnce(on_created, self, country, std::move(wrapped_callback)));
  };

  StartEngineProcess(
      base::BindOnce(on_start, AsWeakPtr(), country, std::move(callback)));
}

void RewardsServiceImpl::GetUserType(
    base::OnceCallback<void(mojom::UserType)> callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         mojom::UserType::kUnconnected);
  }

  auto on_external_wallet =
      [](base::OnceCallback<void(mojom::UserType)> callback,
         mojom::ExternalWalletPtr wallet) {
        std::move(callback).Run(wallet ? mojom::UserType::kConnected
                                       : mojom::UserType::kUnconnected);
      };

  GetExternalWallet(base::BindOnce(on_external_wallet, std::move(callback)));
}

bool RewardsServiceImpl::IsTermsOfServiceUpdateRequired() {
  if (!prefs_->GetBoolean(prefs::kEnabled)) {
    return false;
  }
  int params_version = RewardsParametersFromPrefs(*prefs_)->tos_version;
  int user_version = prefs_->GetInteger(prefs::kTosVersion);
  return user_version > 0 && user_version < params_version;
}

void RewardsServiceImpl::AcceptTermsOfServiceUpdate() {
  if (IsTermsOfServiceUpdateRequired()) {
    int params_version = RewardsParametersFromPrefs(*prefs_)->tos_version;
    prefs_->SetInteger(prefs::kTosVersion, params_version);
    for (auto& observer : observers_) {
      observer.OnTermsOfServiceUpdateAccepted();
    }
  }
}

std::string RewardsServiceImpl::GetCountryCode() const {
  const auto& declared_geo = prefs_->GetString(prefs::kDeclaredGeo);
  return !declared_geo.empty()
             ? declared_geo
             : std::string(
                   country_codes::CountryId::Deserialize(
                       prefs_->GetInteger(
                           regional_capabilities::prefs::kCountryIDAtInstall))
                       .CountryCode());
}

void RewardsServiceImpl::GetAvailableCountries(
    GetAvailableCountriesCallback callback) const {
  // TODO(https://github.com/brave/brave-browser/issues/48713): This is a case
  // of `-Wexit-time-destructors` violation and `[[clang::no_destroy]]` has been
  // added in the meantime to fix the build error. Remove this attribute and
  // provide a proper fix.
  [[clang::no_destroy]] static const std::vector<std::string> kISOCountries =
      GetISOCountries();

  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), kISOCountries);
  }

  auto on_external_wallet = [](GetAvailableCountriesCallback callback,
                               mojom::ExternalWalletPtr wallet) {
    // If the user is not currently connected to any wallet provider, then all
    // ISO country codes are available.
    if (!wallet) {
      return std::move(callback).Run(kISOCountries);
    }

    // If the user is currently connected to a bitFlyer wallet, then the only
    // available countries are |kBitflyerCountries|.
    if (wallet->type == internal::constant::kWalletBitflyer) {
      return std::move(callback).Run(std::vector<std::string>(
          kBitflyerCountries.begin(), kBitflyerCountries.end()));
    }

    // If the user is currently connected to any other external wallet provider,
    // then remove |kBitflyerCountries| from the list of ISO countries.
    // TODO(https://github.com/brave/brave-browser/issues/48713): This is a case
    // of `-Wexit-time-destructors` violation and `[[clang::no_destroy]]` has
    // been added in the meantime to fix the build error. Remove this attribute
    // and provide a proper fix.
    [[clang::no_destroy]] static const std::vector<std::string>
        kNonBitflyerCountries = []() {
          auto countries = kISOCountries;
          auto to_remove =
              std::ranges::remove_if(countries, [](const std::string& country) {
                return kBitflyerCountries.contains(country);
              });
          countries.erase(to_remove.begin(), to_remove.end());
          return countries;
        }();

    return std::move(callback).Run(kNonBitflyerCountries);
  };

  engine()->GetExternalWallet(
      base::BindOnce(on_external_wallet, std::move(callback)));
}

void RewardsServiceImpl::GetActivityInfoList(
    uint32_t start,
    uint32_t limit,
    mojom::ActivityInfoFilterPtr filter,
    GetPublisherInfoListCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         std::vector<mojom::PublisherInfoPtr>());
  }

  engine()->GetActivityInfoList(
      start, limit, std::move(filter),
      base::BindOnce(&RewardsServiceImpl::OnGetPublisherInfoList, AsWeakPtr(),
                     std::move(callback)));
}

void RewardsServiceImpl::GetPublishersVisitedCount(
    base::OnceCallback<void(int)> callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), 0);
  }
  engine()->GetPublishersVisitedCount(std::move(callback));
}

void RewardsServiceImpl::GetExcludedList(
    GetPublisherInfoListCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         std::vector<mojom::PublisherInfoPtr>());
  }

  engine()->GetExcludedList(
      base::BindOnce(&RewardsServiceImpl::OnGetPublisherInfoList, AsWeakPtr(),
                     std::move(callback)));
}

void RewardsServiceImpl::OnGetPublisherInfoList(
    GetPublisherInfoListCallback callback,
    std::vector<mojom::PublisherInfoPtr> list) {
  std::move(callback).Run(std::move(list));
}

void RewardsServiceImpl::OnRestorePublishers(const mojom::Result result) {
  if (result != mojom::Result::OK) {
    return;
  }

  for (auto& observer : observers_) {
    observer.OnExcludedSitesChanged(
        this, "-1", static_cast<int>(mojom::PublisherExclude::ALL));
  }
}

void RewardsServiceImpl::RestorePublishers() {
  if (!Connected()) {
    return;
  }

  engine()->RestorePublishers(
      base::BindOnce(&RewardsServiceImpl::OnRestorePublishers, AsWeakPtr()));
}

std::string RewardsServiceImpl::UrlMethodToRequestType(
    mojom::UrlMethod method) {
  switch (method) {
    case mojom::UrlMethod::GET:
      return "GET";
    case mojom::UrlMethod::POST:
      return "POST";
    case mojom::UrlMethod::PUT:
      return "PUT";
    case mojom::UrlMethod::PATCH:
      return "PATCH";
    case mojom::UrlMethod::DEL:
      return "DELETE";
  }
  NOTREACHED();
}

void RewardsServiceImpl::Shutdown() {
  service_state_ = ServiceState::kShutdown;
  restart_timer_.Stop();
  profile_pref_change_registrar_.RemoveAll();
  policy_initialization_waiter_.reset();
  conversion_monitor_.Stop();

  RemoveObserver(notification_service_.get());

  if (extension_observer_) {
    RemoveObserver(extension_observer_.get());
  }

  DestroySession(mojom::Result::FAILED);
  RunCallbacks(complete_reset_callbacks_, false);

  RewardsService::Shutdown();
}

void RewardsServiceImpl::OnEngineInitialized() {
  RecordBackendP3AStats(/*delay_report*/ true);
  engine_session_->p3a_daily_timer().Start(
      FROM_HERE, base::Time::Now() + kP3ADailyReportInterval,
      base::BindOnce(&RewardsServiceImpl::OnP3ADailyTimer, AsWeakPtr()));

  for (auto& observer : observers_) {
    observer.OnRewardsInitialized(this);
  }
}

void RewardsServiceImpl::OnReconcileComplete(
    mojom::Result result,
    mojom::ContributionInfoPtr contribution) {
  if (result == mojom::Result::OK &&
      contribution->type == mojom::RewardsType::RECURRING_TIP) {
    ShowNotificationTipsPaid();
  }

  if (result == mojom::Result::OK) {
    RecordBackendP3AStats();
  }

  for (auto& observer : observers_) {
    observer.OnReconcileComplete(this, result, contribution->contribution_id,
                                 contribution->amount, contribution->type,
                                 contribution->processor);
  }
}

void RewardsServiceImpl::LoadURL(mojom::UrlRequestPtr request,
                                 LoadURLCallback callback) {
  if (!request || request->url.empty()) {
    auto response = mojom::UrlResponse::New();
    response->status_code = net::HTTP_BAD_REQUEST;
    std::move(callback).Run(std::move(response));
    return;
  }

  GURL parsed_url(request->url);
  if (!parsed_url.is_valid()) {
    auto response = mojom::UrlResponse::New();
    response->url = request->url;
    response->status_code = net::HTTP_BAD_REQUEST;
    std::move(callback).Run(std::move(response));
    return;
  }

  if (test_response_callback_) {
    std::string test_response;
    base::flat_map<std::string, std::string> test_headers;
    int response_status_code = net::HTTP_OK;
    test_response_callback_.Run(request->url, static_cast<int>(request->method),
                                &response_status_code, &test_response,
                                &test_headers);

    auto response = mojom::UrlResponse::New();
    response->url = request->url;
    response->status_code = response_status_code;
    response->body = test_response;
    response->headers = std::move(test_headers);
    std::move(callback).Run(std::move(response));
    return;
  }

  auto net_request = std::make_unique<network::ResourceRequest>();
  net_request->url = parsed_url;
  net_request->method = UrlMethodToRequestType(request->method);
  net_request->load_flags = request->load_flags;

  // Loading Twitter requires credentials
  if (net_request->url.DomainIs("twitter.com")) {
    net_request->credentials_mode = network::mojom::CredentialsMode::kInclude;

#if BUILDFLAG(IS_ANDROID)
    net_request->headers.SetHeader(net::HttpRequestHeaders::kUserAgent,
                                   "DESKTOP");
#endif

  } else {
    net_request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  }

  for (const auto& header : request->headers) {
    net_request->headers.AddHeaderFromString(header);
  }

  auto loader = network::SimpleURLLoader::Create(
      std::move(net_request), GetNetworkTrafficAnnotationTagForURLLoad());
  loader->SetAllowHttpErrorResults(true);
  loader->SetRetryOptions(
      kRetriesCountOnNetworkChange,
      network::SimpleURLLoader::RetryMode::RETRY_ON_NETWORK_CHANGE);

  if (!request->content.empty()) {
    loader->AttachStringForUpload(request->content, request->content_type);
  }

  auto loader_it = engine_session_->url_loaders().insert(
      engine_session_->url_loaders().begin(), std::move(loader));
  loader_it->get()->DownloadToStringOfUnboundedSizeUntilCrashAndDie(
      storage_partition_->GetURLLoaderFactoryForBrowserProcess().get(),
      base::BindOnce(&RewardsServiceImpl::OnURLLoaderComplete,
                     base::Unretained(this), loader_it, std::move(callback)));
}

void RewardsServiceImpl::OnURLLoaderComplete(
    SimpleURLLoaderList::iterator loader_it,
    LoadURLCallback callback,
    std::optional<std::string> response_body) {
  auto loader = std::move(*loader_it);
  engine_session_->url_loaders().erase(loader_it);

  auto response = mojom::UrlResponse::New();
  response->body = response_body ? *response_body : "";

  if (loader->NetError() != net::OK) {
    response->error = net::ErrorToString(loader->NetError());
  }

  int response_code = -1;
  if (loader->ResponseInfo() && loader->ResponseInfo()->headers) {
    response_code = loader->ResponseInfo()->headers->response_code();
  }
  response->status_code = response_code;

  const auto url = loader->GetFinalURL();
  response->url = url.spec();

  if (loader->ResponseInfo()) {
    scoped_refptr<net::HttpResponseHeaders> headersList =
        loader->ResponseInfo()->headers;

    if (headersList) {
      size_t iter = 0;
      std::string key;
      std::string value;
      while (headersList->EnumerateHeaderLines(&iter, &key, &value)) {
        key = base::ToLowerASCII(key);
        response->headers[key] = value;
      }
    }
  }

  if (response_body && !response_body->empty() && loader->ResponseInfo() &&
      loader->ResponseInfo()->mime_type.contains("json")) {
    json_sanitizer_task_runner_->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](std::optional<std::string> response_body,
               LoadURLCallback callback, mojom::UrlResponsePtr response,
               scoped_refptr<base::SequencedTaskRunner> post_response_runner) {
              api_request_helper::ParseJsonNonBlocking(
                  *response_body,
                  base::BindOnce(
                      [](LoadURLCallback callback,
                         mojom::UrlResponsePtr response,
                         const scoped_refptr<base::SequencedTaskRunner>&
                             post_response_runner,
                         api_request_helper::ValueOrError result) {
                        if (result.has_value()) {
                          std::string json;
                          base::JSONWriter::Write(std::move(result).value(),
                                                  &json);
                          response->body = std::move(json);
                        } else {
                          response->body = {};
                          VLOG(0) << "Response sanitization error: "
                                  << result.error();
                        }

                        post_response_runner->PostTask(
                            FROM_HERE, base::BindOnce(std::move(callback),
                                                      std::move(response)));
                      },
                      std::move(callback), std::move(response),
                      std::move(post_response_runner)));
            },
            std::move(response_body), std::move(callback), std::move(response),
            base::SequencedTaskRunner::GetCurrentDefault()));

    return;
  }

  std::move(callback).Run(std::move(response));
}

void RewardsServiceImpl::GetSPLTokenAccountBalance(
    const std::string& solana_address,
    const std::string& token_mint_address,
    GetSPLTokenAccountBalanceCallback callback) {
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  if (!brave_wallet_service_) {
    std::move(callback).Run(nullptr);
    return;
  }

  brave_wallet_service_->json_rpc_service()->GetSPLTokenAccountBalance(
      solana_address, token_mint_address, brave_wallet::mojom::kSolanaMainnet,
      base::BindOnce(&RewardsServiceImpl::OnGetSPLTokenAccountBalance,
                     AsWeakPtr(), std::move(callback)));
#else
  std::move(callback).Run(nullptr);
#endif
}

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
void RewardsServiceImpl::OnGetSPLTokenAccountBalance(
    GetSPLTokenAccountBalanceCallback callback,
    const std::string& amount,
    uint8_t decimals,
    const std::string& amount_string,
    brave_wallet::mojom::SolanaProviderError error,
    const std::string& error_message) {
  if (error != brave_wallet::mojom::SolanaProviderError::kSuccess) {
    BLOG(0, "Unable to retrieve Solana account balance: " << error);
    std::move(callback).Run(nullptr);
    return;
  }

  auto balance = mojom::SolanaAccountBalance::New();
  balance->amount = amount;
  balance->decimals = decimals;
  std::move(callback).Run(std::move(balance));
}
#endif

void RewardsServiceImpl::GetRewardsParameters(
    GetRewardsParametersCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), nullptr);
  }

  engine()->GetRewardsParameters(
      base::BindOnce(&OnGetRewardsParameters, std::move(callback)));
}

void RewardsServiceImpl::FetchUICards(FetchUICardsCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), std::nullopt);
  }
  engine()->FetchUICards(std::move(callback));
}

void RewardsServiceImpl::OnGetRewardsParameters(
    GetRewardsParametersCallback callback,
    mojom::RewardsParametersPtr parameters) {
  if (parameters) {
    if (base::FeatureList::IsEnabled(
            features::kAllowUnsupportedWalletProvidersFeature)) {
      parameters->wallet_provider_regions.clear();
    }
  }

  std::move(callback).Run(std::move(parameters));
}

std::vector<std::string> RewardsServiceImpl::GetExternalWalletProviders()
    const {
  std::vector<std::string> providers;

  if (IsBitFlyerCountry()) {
    providers.push_back(internal::constant::kWalletBitflyer);
  } else if (GetCountryCode() == "IN") {
    providers.push_back(internal::constant::kWalletZebPay);
  } else {
    providers.push_back(internal::constant::kWalletUphold);
  }

  if (base::FeatureList::IsEnabled(
          features::kAllowSelfCustodyProvidersFeature)) {
    providers.push_back(internal::constant::kWalletSolana);
  }

  return providers;
}

void RewardsServiceImpl::GetReconcileStamp(GetReconcileStampCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), 0);
  }

  engine()->GetReconcileStamp(std::move(callback));
}

void RewardsServiceImpl::StopEngine(StopEngineCallback callback) {
  BLOG(1, "Shutting down rewards process");
  restart_timer_.Stop();
  if (!engine_session_) {
    BLOG(1, "Rewards process not running");
    std::move(callback).Run(mojom::Result::OK);
    return;
  }

  engine_session_->Stop(std::move(callback));
}

void RewardsServiceImpl::DestroySession(mojom::Result stop_result) {
  if (!engine_session_) {
    return;
  }

  auto session = std::move(engine_session_);
  session->TearDown(stop_result);
}

void RewardsServiceImpl::OnEngineStoppedForReset(mojom::Result result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (service_state_ != ServiceState::kResetting) {
    return;
  }

  StartResetCleanup();
}

void RewardsServiceImpl::StartResetCleanup() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  p3a::RecordNoWalletCreatedForAllMetrics();
  prefs_->ClearPrefsWithPrefixSilently(pref_prefix);
  diagnostic_log_->Delete(base::BindOnce(
      &RewardsServiceImpl::OnDiagnosticLogDeletedForCompleteReset,
      AsWeakPtr()));

  p3a::RecordAdTypesEnabled(prefs_);
}

void RewardsServiceImpl::OnDiagnosticLogDeletedForCompleteReset(bool success) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (service_state_ != ServiceState::kResetting) {
    return;
  }

  const std::vector<base::FilePath> paths = {publisher_info_db_path_,
                                             creator_prefix_store_path_};
  file_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&DeleteFilesOnFileTaskRunner, paths),
      base::BindOnce(&RewardsServiceImpl::OnFilesDeletedForCompleteReset,
                     AsWeakPtr()));
}

void RewardsServiceImpl::GetUserPreferenceValue(
    const std::string& path,
    GetUserPreferenceValueCallback callback) {
  std::move(callback).Run(prefs_->GetValue(path).Clone());
}

void RewardsServiceImpl::SetUserPreferenceValue(
    const std::string& path,
    base::Value value,
    SetUserPreferenceValueCallback callback) {
  prefs_->Set(path, std::move(value));
  std::move(callback).Run();
}

void RewardsServiceImpl::ClearUserPreferenceValue(
    const std::string& path,
    ClearUserPreferenceValueCallback callback) {
  prefs_->ClearPref(path);
  std::move(callback).Run();
}

void RewardsServiceImpl::GetPublisherMinVisitTime(
    GetPublisherMinVisitTimeCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), 0);
  }

  engine()->GetPublisherMinVisitTime(std::move(callback));
}

void RewardsServiceImpl::SetPublisherMinVisitTime(
    int duration_in_seconds) const {
  if (!Connected()) {
    return;
  }

  engine()->SetPublisherMinVisitTime(duration_in_seconds);
}

void RewardsServiceImpl::GetPublisherMinVisits(
    GetPublisherMinVisitsCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), 0);
  }

  engine()->GetPublisherMinVisits(std::move(callback));
}

void RewardsServiceImpl::SetPublisherMinVisits(int visits) const {
  if (!Connected()) {
    return;
  }

  engine()->SetPublisherMinVisits(visits);
}

void RewardsServiceImpl::OnGetBalanceReport(
    GetBalanceReportCallback callback,
    const mojom::Result result,
    mojom::BalanceReportInfoPtr report) {
  std::move(callback).Run(result, std::move(report));
}

void RewardsServiceImpl::GetBalanceReport(const uint32_t month,
                                          const uint32_t year,
                                          GetBalanceReportCallback callback) {
  if (!Connected() || month < 1 || month > 12) {
    return DeferCallback(FROM_HERE, std::move(callback), mojom::Result::FAILED,
                         nullptr);
  }

  engine()->GetBalanceReport(
      static_cast<mojom::ActivityMonth>(month), year,
      base::BindOnce(&RewardsServiceImpl::OnGetBalanceReport, AsWeakPtr(),
                     std::move(callback)));
}

void RewardsServiceImpl::NotifyPublisherPageVisit(
    mojom::VisitDataPtr visit_data) {
  if (!Connected()) {
    return;
  }
  uint32_t tab_id = visit_data->tab_id;
  engine()->NotifyPublisherPageVisit(tab_id, std::move(visit_data), "");
}

void RewardsServiceImpl::NotifyPublisherPageVisit(uint64_t tab_id,
                                                  const std::string& url) {
  GURL parsed_url(url);
  if (!parsed_url.is_valid()) {
    return;
  }

  if (base::FeatureList::IsEnabled(
          features::kPlatformCreatorDetectionFeature)) {
    if (IsMediaPlatformURL(parsed_url)) {
      return;
    }
  }

  auto publisher_domain = GetPublisherDomainFromURL(parsed_url);
  if (!publisher_domain) {
    DeferCallback(FROM_HERE,
                  base::BindOnce(&RewardsServiceImpl::OnPanelPublisherInfo,
                                 AsWeakPtr(), mojom::Result::NOT_FOUND,
                                 mojom::PublisherInfoPtr(), tab_id));
    return;
  }

  if (!Connected()) {
    return;
  }

  mojom::VisitDataPtr visit_data = mojom::VisitData::New();
  visit_data->domain = *publisher_domain;
  visit_data->name = *publisher_domain;
  visit_data->path = parsed_url.has_path() ? parsed_url.PathForRequest() : "";
  visit_data->url =
      base::StrCat({parsed_url.scheme(), "://", *publisher_domain, "/"});

  engine()->NotifyPublisherPageVisit(tab_id, std::move(visit_data), "");
}

void RewardsServiceImpl::OnPanelPublisherInfo(mojom::Result result,
                                              mojom::PublisherInfoPtr info,
                                              uint64_t tab_id) {
  if (result != mojom::Result::OK && result != mojom::Result::NOT_FOUND) {
    return;
  }

  for (auto& observer : observers_) {
    observer.OnPanelPublisherInfo(this, result, info.get(), tab_id);
  }
}

void RewardsServiceImpl::FetchFavIcon(const std::string& url,
                                      const std::string& favicon_key,
                                      FetchFavIconCallback callback) {
  GURL parsedUrl(url);

  if (!parsedUrl.is_valid()) {
    return std::move(callback).Run(false, "");
  }

  auto it = engine_session_->current_media_fetchers().find(url);
  if (it != engine_session_->current_media_fetchers().end()) {
    BLOG(1, "Already fetching favicon");
    return std::move(callback).Run(false, "");
  }

  if (!request_image_callback_.is_null()) {
    engine_session_
        ->current_media_fetchers()[url] = request_image_callback_.Run(
        parsedUrl,
        base::BindOnce(
            &RewardsServiceImpl::OnFetchFavIconCompleted, AsWeakPtr(),
            // Internally, BitmapFetcherService::OnFetchComplete() passes the
            // bitmap to the request via NotifyImageChanged(), and then drops
            // the request. BitmapFetcherRequest::NotifyImageChanged(), however,
            // fails to call the callback if !bitmap || bitmap->empty(), hence
            // BitmapFetcherService might end up dropping the callback while
            // dropping the request.
            // Wrap the callback until upstream sorts out the issue!
            mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                        false, ""),
            favicon_key, parsedUrl),
        GetNetworkTrafficAnnotationTagForFaviconFetch());
  } else {
    std::move(callback).Run(false, "");
  }
}

void RewardsServiceImpl::OnFetchFavIconCompleted(FetchFavIconCallback callback,
                                                 const std::string& favicon_key,
                                                 const GURL& url,
                                                 SkBitmap image) {
  GURL favicon_url(favicon_key);
  gfx::Image gfx_image = gfx::Image::CreateFrom1xBitmap(image);

  favicon_service_->SetOnDemandFavicons(
      favicon_url, url, favicon_base::IconType::kFavicon, gfx_image,
      base::BindOnce(&RewardsServiceImpl::OnSetOnDemandFaviconComplete,
                     AsWeakPtr(), favicon_url.spec(), std::move(callback)));

  if (engine_session_) {
    auto it_url = engine_session_->current_media_fetchers().find(url.spec());
    if (it_url != engine_session_->current_media_fetchers().end()) {
      engine_session_->current_media_fetchers().erase(it_url);
    }
  }
}

void RewardsServiceImpl::OnSetOnDemandFaviconComplete(
    const std::string& favicon_url,
    FetchFavIconCallback callback,
    bool success) {
  std::move(callback).Run(success, favicon_url);
}

void RewardsServiceImpl::GetPublisherBanner(
    const std::string& publisher_id,
    GetPublisherBannerCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), nullptr);
  }

  engine()->GetPublisherBanner(
      publisher_id, base::BindOnce(&RewardsServiceImpl::OnPublisherBanner,
                                   AsWeakPtr(), std::move(callback)));
}

void RewardsServiceImpl::OnPublisherBanner(GetPublisherBannerCallback callback,
                                           mojom::PublisherBannerPtr banner) {
  std::move(callback).Run(std::move(banner));
}

void RewardsServiceImpl::OnSaveRecurringTip(OnTipCallback callback,
                                            mojom::Result result) {
  for (auto& observer : observers_) {
    observer.OnRecurringTipSaved(this, result == mojom::Result::OK);
  }

  std::move(callback).Run(result);
}

void RewardsServiceImpl::SaveRecurringTip(const std::string& publisher_key,
                                          double amount,
                                          OnTipCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), mojom::Result::FAILED);
  }

  mojom::RecurringTipPtr info = mojom::RecurringTip::New();
  info->publisher_key = publisher_key;
  info->amount = amount;
  info->created_at = GetCurrentTimestamp();

  engine()->SaveRecurringTip(
      std::move(info), base::BindOnce(&RewardsServiceImpl::OnSaveRecurringTip,
                                      AsWeakPtr(), std::move(callback)));
}

void RewardsServiceImpl::SendContribution(
    const std::string& publisher_key,
    double amount,
    bool set_monthly,
    base::OnceCallback<void(bool)> callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), false);
  }

  engine()->SendContribution(
      publisher_key, amount, set_monthly,
      base::BindOnce(&RewardsServiceImpl::OnContributionSent, AsWeakPtr(),
                     set_monthly, std::move(callback)));
}

void RewardsServiceImpl::OnContributionSent(
    bool set_monthly,
    base::OnceCallback<void(bool)> callback,
    bool success) {
  if (set_monthly) {
    for (auto& observer : observers_) {
      observer.OnRecurringTipSaved(this, success);
    }
  }

  RecordBackendP3AStats(/*delay_report*/ true);

  std::move(callback).Run(success);
}

void RewardsServiceImpl::IsPublisherRegistered(
    const std::string& publisher_id,
    base::OnceCallback<void(bool)> callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), false);
  }

  engine()->IsPublisherRegistered(publisher_id, std::move(callback));
}

void RewardsServiceImpl::GetPublisherInfo(const std::string& publisher_key,
                                          GetPublisherInfoCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), mojom::Result::FAILED,
                         nullptr);
  }

  engine()->GetPublisherInfo(publisher_key, std::move(callback));
}

void RewardsServiceImpl::GetPublisherPanelInfo(
    const std::string& publisher_key,
    GetPublisherInfoCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), mojom::Result::FAILED,
                         nullptr);
  }

  engine()->GetPublisherPanelInfo(publisher_key, std::move(callback));
}

void RewardsServiceImpl::SavePublisherInfo(
    const uint64_t window_id,
    mojom::PublisherInfoPtr publisher_info,
    SavePublisherInfoCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), mojom::Result::FAILED);
  }

  engine()->SavePublisherInfo(window_id, std::move(publisher_info),
                              std::move(callback));
}

void RewardsServiceImpl::GetRecurringTips(GetRecurringTipsCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         std::vector<mojom::PublisherInfoPtr>());
  }

  engine()->GetRecurringTips(std::move(callback));
}

void RewardsServiceImpl::GetOneTimeTips(GetOneTimeTipsCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         std::vector<mojom::PublisherInfoPtr>());
  }

  engine()->GetOneTimeTips(std::move(callback));
}

void RewardsServiceImpl::OnRecurringTip(const mojom::Result result) {
  bool success = result == mojom::Result::OK;
  for (auto& observer : observers_) {
    observer.OnRecurringTipRemoved(this, success);
  }
}

void RewardsServiceImpl::RemoveRecurringTip(const std::string& publisher_key) {
  if (!Connected()) {
    return;
  }

  engine()->RemoveRecurringTip(
      publisher_key,
      base::BindOnce(&RewardsServiceImpl::OnRecurringTip, AsWeakPtr()));
}

void RewardsServiceImpl::OnSetPublisherExclude(const std::string& publisher_key,
                                               const bool exclude,
                                               const mojom::Result result) {
  if (result != mojom::Result::OK) {
    return;
  }

  for (auto& observer : observers_) {
    observer.OnExcludedSitesChanged(this, publisher_key, exclude);
  }
}

void RewardsServiceImpl::SetPublisherExclude(const std::string& publisher_key,
                                             bool exclude) {
  if (!Connected()) {
    return;
  }

  mojom::PublisherExclude status = exclude ? mojom::PublisherExclude::EXCLUDED
                                           : mojom::PublisherExclude::INCLUDED;

  engine()->SetPublisherExclude(
      publisher_key, status,
      base::BindOnce(&RewardsServiceImpl::OnSetPublisherExclude, AsWeakPtr(),
                     publisher_key, exclude));
}

RewardsNotificationService* RewardsServiceImpl::GetNotificationService() const {
  return notification_service_.get();
}

void RewardsServiceImpl::ShowNotificationTipsPaid() {
  RewardsNotificationService::RewardsNotificationArgs args;
  notification_service_->AddNotification(
      RewardsNotificationService::REWARDS_NOTIFICATION_TIPS_PROCESSED, args,
      "rewards_notification_tips_processed");
}

void RewardsServiceImpl::WriteDiagnosticLog(const std::string& file,
                                            const int line,
                                            const int verbose_level,
                                            const std::string& message) {
  if (engine_for_testing_ || service_state_ != ServiceState::kActive) {
    return;
  }

  if (verbose_level > kDiagnosticLogMaxVerboseLevel ||
      verbose_level > persist_log_level_) {
    return;
  }

  diagnostic_log_->Write(
      message, base::Time::Now(), file, line, verbose_level,
      base::BindOnce(&RewardsServiceImpl::OnDiagnosticLogWritten, AsWeakPtr()));
}

void RewardsServiceImpl::OnDiagnosticLogWritten(const bool success) {
  DCHECK(success);
}

void RewardsServiceImpl::LoadDiagnosticLog(const int num_lines,
                                           LoadDiagnosticLogCallback callback) {
  diagnostic_log_->ReadLastNLines(
      num_lines, base::BindOnce(&RewardsServiceImpl::OnDiagnosticLogLoaded,
                                AsWeakPtr(), std::move(callback)));
}

void RewardsServiceImpl::OnDiagnosticLogLoaded(
    LoadDiagnosticLogCallback callback,
    const std::string& value) {
  std::move(callback).Run(value);
}

void RewardsServiceImpl::ClearDiagnosticLog(
    ClearDiagnosticLogCallback callback) {
  diagnostic_log_->Delete(std::move(callback));
}

void RewardsServiceImpl::Log(const std::string& file,
                             int32_t line,
                             int32_t verbose_level,
                             const std::string& message) {
  WriteDiagnosticLog(file, line, verbose_level, message);

  const int vlog_level =
      ::logging::GetVlogLevelHelper(file.c_str(), strlen(file.c_str()));
  if (verbose_level <= vlog_level) {
    ::logging::LogMessage(file.c_str(), line, -verbose_level).stream()
        << message;
  }
}

mojom::RewardsEngineOptionsPtr RewardsServiceImpl::HandleFlags(
    const RewardsFlags& flags) {
  auto options = mojom::RewardsEngineOptions::New();

  if (flags.environment) {
    switch (*flags.environment) {
      case RewardsFlags::Environment::kDevelopment:
        options->environment = mojom::Environment::kDevelopment;
        break;
      case RewardsFlags::Environment::kStaging:
        options->environment = mojom::Environment::kStaging;
        break;
      case RewardsFlags::Environment::kProduction:
        options->environment = mojom::Environment::kProduction;
        break;
    }
  } else {
    options->environment = GetDefaultServerEnvironment();
  }

  options->gate3_url = brave_domains::GetGate3URL();

  if (flags.reconcile_interval) {
    options->reconcile_interval = *flags.reconcile_interval;
  }

  if (flags.retry_interval) {
    options->retry_interval = *flags.retry_interval;
  }

  if (flags.check_linkage_interval) {
    options->check_linkage_interval = *flags.check_linkage_interval;
  }

  // The "persist-logs" command-line flag is deprecated and will be removed
  // in a future version. Use --enable-features=BraveRewardsVerboseLogging
  // instead.
  if (flags.persist_logs) {
    persist_log_level_ = kDiagnosticLogMaxVerboseLevel;
  }

  return options;
}

void RewardsServiceImpl::GetRewardsInternalsInfo(
    GetRewardsInternalsInfoCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), nullptr);
  }

  engine()->GetRewardsInternalsInfo(std::move(callback));
}

void RewardsServiceImpl::OnTip(const std::string& publisher_key,
                               double amount,
                               bool recurring,
                               OnTipCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), mojom::Result::FAILED);
  }

  RecordBackendP3AStats(/*delay_report*/ true);

  if (recurring) {
    return SaveRecurringTip(publisher_key, amount, std::move(callback));
  }

  engine()->OneTimeTip(publisher_key, amount, std::move(callback));
}

bool RewardsServiceImpl::Connected() const {
  return engine_session_ && engine_session_->IsConnected();
}

void RewardsServiceImpl::StartProcessForTesting(base::OnceClosure callback) {
  StartEngineProcess(base::BindOnce(
      [](base::OnceClosure callback, bool started) {
        if (started) {
          std::move(callback).Run();
        }
      },
      std::move(callback)));
}

void RewardsServiceImpl::SetEngineEnvForTesting() {
  engine_for_testing_ = true;
}

void RewardsServiceImpl::PrepareEngineEnvForTesting(
    mojom::RewardsEngineOptions& options) {
  if (!engine_for_testing_) {
    return;
  }

  options.is_testing = true;
  options.retry_interval = 1;

  prefs_->SetInteger(prefs::kMinVisitTime, 1);
}

void RewardsServiceImpl::StartContributionsForTesting() {
  if (!Connected()) {
    return;
  }

  engine()->StartContributionsForTesting();  // IN-TEST
}

void RewardsServiceImpl::GetEnvironment(GetEnvironmentCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         GetDefaultServerEnvironment());
  }
  engine()->GetEnvironment(std::move(callback));
}

p3a::ConversionMonitor* RewardsServiceImpl::GetP3AConversionMonitor() {
  return &conversion_monitor_;
}

void RewardsServiceImpl::OnRewardsPageShown() {
  p3a::RecordRewardsPageViews(prefs_, true);
}

void RewardsServiceImpl::PublisherListNormalized(
    std::vector<mojom::PublisherInfoPtr> list) {
  for (auto& observer : observers_) {
    std::vector<mojom::PublisherInfoPtr> new_list;
    for (const auto& publisher : list) {
      if (publisher->percent >= 1) {
        new_list.push_back(publisher->Clone());
      }
    }
    observer.OnPublisherListNormalized(this, std::move(new_list));
  }
}

void RewardsServiceImpl::OnPublisherRegistryUpdated() {
  for (auto& observer : observers_) {
    observer.OnPublisherRegistryUpdated();
  }
}

void RewardsServiceImpl::OnPublisherUpdated(const std::string& publisher_id) {
  for (auto& observer : observers_) {
    observer.OnPublisherUpdated(publisher_id);
  }
}

void RewardsServiceImpl::RefreshPublisher(const std::string& publisher_key,
                                          RefreshPublisherCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         mojom::PublisherStatus::NOT_VERIFIED, "");
  }
  engine()->RefreshPublisher(
      publisher_key,
      base::BindOnce(&RewardsServiceImpl::OnRefreshPublisher, AsWeakPtr(),
                     std::move(callback), publisher_key));
}

void RewardsServiceImpl::OnRefreshPublisher(RefreshPublisherCallback callback,
                                            const std::string& publisher_key,
                                            mojom::PublisherStatus status) {
  std::move(callback).Run(status, publisher_key);
}

const RewardsNotificationService::RewardsNotificationsMap&
RewardsServiceImpl::GetAllNotifications() {
  return notification_service_->GetAllNotifications();
}

void RewardsServiceImpl::GetShareURL(
    const base::flat_map<std::string, std::string>& args,
    GetShareURLCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), "");
  }

  engine()->GetShareURL(args, std::move(callback));
}

void RewardsServiceImpl::FetchBalance(FetchBalanceCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), nullptr);
  }

  engine()->FetchBalance(std::move(callback));
}

void RewardsServiceImpl::GetExternalWallet(GetExternalWalletCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), nullptr);
  }

  engine()->GetExternalWallet(std::move(callback));
}

void RewardsServiceImpl::BeginExternalWalletLogin(
    const std::string& wallet_type,
    BeginExternalWalletLoginCallback callback) {
  if (!Connected() || !IsValidWalletType(wallet_type)) {
    return DeferCallback(FROM_HERE, std::move(callback), nullptr);
  }

  engine()->BeginExternalWalletLogin(
      wallet_type,
      base::BindOnce(&RewardsServiceImpl::OnExternalWalletLoginStarted,
                     AsWeakPtr(), std::move(callback)));
}

void RewardsServiceImpl::OnExternalWalletLoginStarted(
    BeginExternalWalletLoginCallback callback,
    mojom::ExternalWalletLoginParamsPtr params) {
  if (!params || params->cookies.empty()) {
    std::move(callback).Run(std::move(params));
    return;
  }

  GURL url(params->url);
  CHECK(url.is_valid());

  // For each cookie, we'll need to set the cookie and provide a callback for
  // when the cookie has been set. This barrier callback ensures that once all
  // "set cookie" callbacks have executed, the provided callback will be run.
  base::RepeatingClosure set_cookie_callback = base::BarrierClosure(
      params->cookies.size(),
      base::BindOnce(std::move(callback), params->Clone()));

  auto on_cookie_set = [](base::RepeatingClosure set_cookie_callback,
                          net::CookieAccessResult result) {
    set_cookie_callback.Run();
  };

  auto* cookie_manager =
      storage_partition_->GetCookieManagerForBrowserProcess();

  net::CookieOptions options;
  options.set_include_httponly();
  options.set_same_site_cookie_context(
      net::CookieOptions::SameSiteCookieContext::MakeInclusive());

  base::Time now = base::Time::Now();
  base::Time expiration_time = now + base::Minutes(10);

  for (auto& [key, value] : params->cookies) {
    auto cookie = net::CanonicalCookie::CreateSanitizedCookie(
        url, key, value, /*domain=*/"", std::string(url.path()),
        /*creation_time=*/now, expiration_time, /*last_access_time=*/now,
        /*secure=*/true, /*http_only=*/false, net::CookieSameSite::STRICT_MODE,
        net::COOKIE_PRIORITY_DEFAULT, /*partition_key=*/std::nullopt,
        /*status=*/nullptr);

    cookie_manager->SetCanonicalCookie(
        *cookie,
        net::cookie_util::SimulatedCookieSource(*cookie, url::kHttpsScheme),
        options, base::BindOnce(on_cookie_set, set_cookie_callback));
  }
}

void RewardsServiceImpl::ConnectExternalWallet(
    const std::string& path,
    const std::string& query,
    ConnectExternalWalletCallback callback) {
  const auto path_items = base::SplitString(path, "/", base::TRIM_WHITESPACE,
                                            base::SPLIT_WANT_NONEMPTY);
  if (path_items.empty()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         mojom::ConnectExternalWalletResult::kUnexpected);
  }

  const std::string wallet_type = path_items.at(0);
  base::flat_map<std::string, std::string> query_parameters;

  const auto url = GURL("brave:/" + path + query);
  for (net::QueryIterator it(url); !it.IsAtEnd(); it.Advance()) {
    query_parameters[static_cast<std::string>(it.GetKey())] =
        it.GetUnescapedValue();
  }

  ConnectExternalWallet(wallet_type, query_parameters, std::move(callback));
}

void RewardsServiceImpl::ConnectExternalWallet(
    const std::string& provider,
    const base::flat_map<std::string, std::string>& args,
    ConnectExternalWalletCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         mojom::ConnectExternalWalletResult::kUnexpected);
  }

  auto inner_callback = base::BindOnce(
      [](base::WeakPtr<RewardsServiceImpl> self,
         ConnectExternalWalletCallback callback,
         mojom::ConnectExternalWalletResult result) {
        std::move(callback).Run(result);
        self->RecordBackendP3AStats();
      },
      AsWeakPtr(), std::move(callback));

  engine()->ConnectExternalWallet(provider, args, std::move(inner_callback));
}

void RewardsServiceImpl::ShowNotification(const std::string& type,
                                          const std::vector<std::string>& args,
                                          ShowNotificationCallback callback) {
  if (type.empty()) {
    std::move(callback).Run(mojom::Result::FAILED);
    return;
  }

  RewardsNotificationService::RewardsNotificationArgs notification_args;
  notification_args.push_back(type);
  notification_args.insert(notification_args.end(), args.begin(), args.end());
  notification_service_->AddNotification(
      RewardsNotificationService::REWARDS_NOTIFICATION_GENERAL,
      notification_args, "rewards_notification_general_" + type);

  std::move(callback).Run(mojom::Result::OK);
}

void RewardsServiceImpl::RecordBackendP3AStats(bool delay_report) {
  if (!Connected()) {
    return;
  }

  p3a::RecordRewardsPageViews(prefs_, false);
  p3a::RecordOfferClicks(prefs_, false);

  GetExternalWallet(
      base::BindOnce(&RewardsServiceImpl::OnRecordBackendP3AExternalWallet,
                     AsWeakPtr(), delay_report));
}

void RewardsServiceImpl::OnP3ADailyTimer() {
  if (!Connected()) {
    return;
  }

  RecordBackendP3AStats();
  engine_session_->p3a_daily_timer().Start(
      FROM_HERE, base::Time::Now() + kP3ADailyReportInterval,
      base::BindOnce(&RewardsServiceImpl::OnP3ADailyTimer, AsWeakPtr()));
}

void RewardsServiceImpl::OnRecordBackendP3AExternalWallet(
    bool delay_report,
    mojom::ExternalWalletPtr wallet) {
  if (!Connected()) {
    return;
  }

  if (!wallet || wallet->status != mojom::WalletStatus::kConnected) {
    // Do not report "tips sent" enabled metrics if user does not have a
    // custodial account linked.
    p3a::RecordNoWalletCreatedForAllMetrics();
    return;
  }

  if (delay_report) {
    // Use delay to ensure tips are confirmed when counting.
    engine_session_->p3a_tip_report_timer().Start(
        FROM_HERE, kP3ATipReportDelay,
        base::BindOnce(&RewardsServiceImpl::GetAllContributionsForP3A,
                       AsWeakPtr()));
  } else {
    GetAllContributionsForP3A();
  }
}

void RewardsServiceImpl::GetAllContributionsForP3A() {
  if (!Connected()) {
    return;
  }

  engine()->GetAllContributions(base::BindOnce(
      &RewardsServiceImpl::OnRecordBackendP3AStatsContributions, AsWeakPtr()));
  GetRecurringTips(base::BindOnce(
      &RewardsServiceImpl::OnRecordBackendP3AStatsRecurringTips, AsWeakPtr()));
}

void RewardsServiceImpl::OnRecordBackendP3AStatsContributions(
    std::vector<mojom::ContributionInfoPtr> list) {
  if (!Connected()) {
    return;
  }

  size_t tip_count = 0;

  base::Time now = base::Time::Now();
  for (const auto& contribution : list) {
    if (contribution->type == mojom::RewardsType::ONE_TIME_TIP ||
        contribution->type == mojom::RewardsType::RECURRING_TIP) {
      if (now - base::Time::FromTimeT(contribution->created_at) <
          kP3AMonthlyReportingPeriod) {
        tip_count++;
      }
    }
  }

  p3a::RecordTipsSent(tip_count);
}

void RewardsServiceImpl::OnRecordBackendP3AStatsRecurringTips(
    std::vector<mojom::PublisherInfoPtr> list) {
  if (!Connected()) {
    return;
  }

  p3a::RecordRecurringTipConfigured(!list.empty());
}

mojom::Environment RewardsServiceImpl::GetDefaultServerEnvironment() {
  mojom::Environment environment = mojom::Environment::kStaging;
#if defined(OFFICIAL_BUILD) && BUILDFLAG(IS_ANDROID)
  environment = GetDefaultServerEnvironmentForAndroid();
#elif defined(OFFICIAL_BUILD)
  environment = mojom::Environment::kProduction;
#endif
  return environment;
}

#if BUILDFLAG(IS_ANDROID)
mojom::Environment RewardsServiceImpl::GetDefaultServerEnvironmentForAndroid() {
  auto result = mojom::Environment::kProduction;
  bool use_staging = false;
  if (prefs_) {
    use_staging = prefs_->GetBoolean(prefs::kUseRewardsStagingServer);
  }

  if (use_staging) {
    result = mojom::Environment::kStaging;
  }

  return result;
}
#endif

void RewardsServiceImpl::ReconcileStampReset() {
  for (auto& observer : observers_) {
    observer.ReconcileStampReset();
  }
}

void RewardsServiceImpl::RunDBTransaction(mojom::DBTransactionPtr transaction,
                                          RunDBTransactionCallback callback) {
  engine_session_->rewards_database()->RunDBTransaction(std::move(transaction),
                                                        std::move(callback));
}

void RewardsServiceImpl::UpdateCreatorPrefixStore(
    mojom::HashPrefixDataPtr prefix_data,
    UpdateCreatorPrefixStoreCallback callback) {
  engine_session_->creator_prefix_store()->UpdatePrefixes(
      std::move(prefix_data), std::move(callback));
}

void RewardsServiceImpl::CreatorPrefixStoreContains(
    const std::string& value,
    CreatorPrefixStoreContainsCallback callback) {
  engine_session_->creator_prefix_store()->ContainsPrefix(value,
                                                          std::move(callback));
}

void RewardsServiceImpl::ForTestingSetTestResponseCallback(
    const GetTestResponseCallback& callback) {
  test_response_callback_ = callback;
}

void RewardsServiceImpl::SetBindEngineFactoryCallbackForTesting(
    BindEngineFactoryCallback callback) {
  bind_engine_factory_ = std::move(callback);
}

void RewardsServiceImpl::GetAllContributions(
    GetAllContributionsCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         std::vector<mojom::ContributionInfoPtr>());
  }

  engine()->GetAllContributions(std::move(callback));
}

void RewardsServiceImpl::ClearAllNotifications() {
  notification_service_->DeleteAllNotifications(false);
}

void RewardsServiceImpl::CompleteReset(SuccessCallback callback) {
  if (service_state_ == ServiceState::kShutdown) {
    return DeferCallback(FROM_HERE, std::move(callback), false);
  }

  restart_timer_.Stop();
  complete_reset_callbacks_.push_back(std::move(callback));
  if (service_state_ == ServiceState::kResetting) {
    return;
  }

  service_state_ = ServiceState::kResetting;
  notification_service_->DeleteAllNotifications(true);

  if (engine_session_) {
    engine_session_->Stop(base::BindOnce(
        &RewardsServiceImpl::OnEngineStoppedForReset, AsWeakPtr()));
  } else {
    StartResetCleanup();
  }
}

void RewardsServiceImpl::OnFilesDeletedForCompleteReset(const bool success) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (service_state_ != ServiceState::kResetting) {
    return;
  }

  service_state_ = ServiceState::kActive;
  auto callbacks = std::exchange(complete_reset_callbacks_, {});
  for (auto& observer : observers_) {
    observer.OnCompleteReset(success);
  }
  RunCallbacks(callbacks, success);
}

void RewardsServiceImpl::ExternalWalletConnected() {
  for (auto& observer : observers_) {
    observer.OnExternalWalletConnected();
  }
}

void RewardsServiceImpl::ExternalWalletLoggedOut() {
  for (auto& observer : observers_) {
    observer.OnExternalWalletLoggedOut();
  }
}

void RewardsServiceImpl::ExternalWalletReconnected() {
  for (auto& observer : observers_) {
    observer.OnExternalWalletReconnected();
  }
}

void RewardsServiceImpl::ExternalWalletDisconnected() {
  for (auto& observer : observers_) {
    observer.OnExternalWalletDisconnected();
  }
}

void RewardsServiceImpl::DeleteLog(DeleteLogCallback callback) {
  diagnostic_log_->Delete(
      base::BindOnce(&RewardsServiceImpl::OnDiagnosticLogDeleted, AsWeakPtr(),
                     std::move(callback)));
}

void RewardsServiceImpl::OnDiagnosticLogDeleted(DeleteLogCallback callback,
                                                bool success) {
  const auto result = success ? mojom::Result::OK : mojom::Result::FAILED;
  std::move(callback).Run(result);
}

void RewardsServiceImpl::GetEventLogs(GetEventLogsCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback),
                         std::vector<mojom::EventLogPtr>());
  }

  engine()->GetEventLogs(std::move(callback));
}

void RewardsServiceImpl::EncryptString(const std::string& value,
                                       EncryptStringCallback callback) {
  auto with_encryptor = [](base::WeakPtr<RewardsServiceImpl> self,
                           std::string value, EncryptStringCallback callback,
                           scoped_refptr<os_crypt_async::Encryptor> encryptor) {
    if (!self) {
      return;
    }
    std::optional<std::string> encrypted;
    if (auto result = encryptor->EncryptString(value)) {
      encrypted = std::string(base::as_string_view(result.value()));
    }
    std::move(callback).Run(std::move(encrypted));
  };

  os_crypt_->GetInstance(
      base::BindOnce(with_encryptor, AsWeakPtr(), value, std::move(callback)));
}

void RewardsServiceImpl::DecryptString(const std::string& value,
                                       DecryptStringCallback callback) {
  auto with_encryptor = [](base::WeakPtr<RewardsServiceImpl> self,
                           std::string value, DecryptStringCallback callback,
                           scoped_refptr<os_crypt_async::Encryptor> encryptor) {
    if (!self) {
      return;
    }
    std::move(callback).Run(encryptor->DecryptData(base::as_byte_span(value)));
  };

  os_crypt_->GetInstance(
      base::BindOnce(with_encryptor, AsWeakPtr(), value, std::move(callback)));
}

void RewardsServiceImpl::GetRewardsWallet(GetRewardsWalletCallback callback) {
  if (!Connected()) {
    return DeferCallback(FROM_HERE, std::move(callback), nullptr);
  }

  engine()->GetRewardsWallet(std::move(callback));
}

base::WeakPtr<RewardsServiceImpl> RewardsServiceImpl::AsWeakPtr() {
  return weak_ptr_factory_.GetWeakPtr();
}

bool RewardsServiceImpl::IsBitFlyerCountry() const {
  return kBitflyerCountries.contains(GetCountryCode());
}

bool RewardsServiceImpl::IsValidWalletType(
    const std::string& wallet_type) const {
  for (auto& provider : GetExternalWalletProviders()) {
    if (wallet_type == provider) {
      return true;
    }
  }
  return false;
}

std::string RewardsServiceImpl::GetExternalWalletType() const {
  if (IsBitFlyerCountry()) {
    return internal::constant::kWalletBitflyer;
  }

  const auto& type = prefs_->GetString(prefs::kExternalWalletType);

  if (IsValidWalletType(type)) {
    return type;
  }

  return internal::constant::kWalletUphold;
}

}  // namespace brave_rewards

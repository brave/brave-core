/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/ios/browser/email_aliases/email_aliases_service_factory_ios.h"

#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "brave/components/brave_account/brave_account_dependent_services.h"
#include "brave/components/brave_account/brave_account_service.h"
#include "brave/components/brave_account/features.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/brave_account/mojom/dependent_services.mojom.h"
#include "brave/components/email_aliases/email_aliases.mojom.h"
#include "brave/components/email_aliases/email_aliases_service.h"
#include "brave/components/email_aliases/features.h"
#include "brave/ios/browser/brave_account/brave_account_dependent_services_factory_ios.h"
#include "brave/ios/browser/brave_account/brave_account_service_factory_ios.h"
#include "components/prefs/pref_service.h"
#include "ios/chrome/browser/shared/model/profile/profile_ios.h"
#include "mojo/public/cpp/bindings/pending_remote.h"

namespace email_aliases {

// static
EmailAliasesService* EmailAliasesServiceFactoryIOS::GetServiceForProfile(
    ProfileIOS* profile) {
  CHECK(profile);
  return GetForProfile(profile);
}

// static
void EmailAliasesServiceFactoryIOS::BindForProfile(
    ProfileIOS* profile,
    mojo::PendingReceiver<mojom::EmailAliasesService> receiver) {
  if (auto* service = GetServiceForProfile(profile)) {
    service->BindInterface(std::move(receiver));
  }
}

EmailAliasesServiceFactoryIOS::EmailAliasesServiceFactoryIOS(PassKey key)
    : TypedProfileKeyedServiceFactoryIOS(std::move(key),
                                         "EmailAliasesService",
                                         ServiceCreation::kCreateWithProfile,
                                         TestingCreation::kNoServiceForTests) {
  // Email Aliases is a Brave Account dependent service, so these factories
  // only exist when Brave Account is enabled.
  CHECK(brave_account::features::IsBraveAccountEnabled());
  CHECK(features::IsEmailAliasesEnabled());
  DependsOn(brave_account::BraveAccountDependentServicesFactoryIOS::
                GetInstance());
  DependsOn(brave_account::BraveAccountServiceFactoryIOS::GetInstance());
}

std::unique_ptr<KeyedService>
EmailAliasesServiceFactoryIOS::BuildServiceInstanceFor(
    ProfileIOS& profile) const {
  PrefService* pref_service = profile.GetPrefs();
  if (!pref_service ||
      !features::IsEmailAliasesEnabledForProfile(*pref_service)) {
    return nullptr;
  }

  mojo::PendingRemote<brave_account::mojom::Authentication> brave_account_auth;
  CHECK_DEREF(brave_account::BraveAccountServiceFactoryIOS::GetFor(&profile))
      .BindInterface(brave_account_auth.InitWithNewPipeAndPassReceiver());

  mojo::PendingRemote<brave_account::mojom::DependentServiceRegistrar>
      dependent_service_registrar;
  CHECK_DEREF(
      brave_account::BraveAccountDependentServicesFactoryIOS::GetFor(&profile))
      .BindInterface(
          dependent_service_registrar.InitWithNewPipeAndPassReceiver());

  return std::make_unique<EmailAliasesService>(
      std::move(brave_account_auth), std::move(dependent_service_registrar),
      profile.GetSharedURLLoaderFactory(), *pref_service);
}

}  // namespace email_aliases

/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_IOS_BROWSER_EMAIL_ALIASES_EMAIL_ALIASES_SERVICE_FACTORY_IOS_H_
#define BRAVE_IOS_BROWSER_EMAIL_ALIASES_EMAIL_ALIASES_SERVICE_FACTORY_IOS_H_

#include <memory>

#include "brave/components/email_aliases/email_aliases.mojom-forward.h"
#include "brave/components/email_aliases/email_aliases_service.h"
#include "ios/chrome/browser/shared/model/profile/typed_profile_keyed_service_factory_ios.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

class KeyedService;
class ProfileIOS;

namespace email_aliases {

class EmailAliasesServiceFactoryIOS
    : public TypedProfileKeyedServiceFactoryIOS<EmailAliasesServiceFactoryIOS,
                                                EmailAliasesService> {
 public:
  // Returns nullptr when Email Aliases is disabled for `profile`.
  static EmailAliasesService* GetServiceForProfile(ProfileIOS* profile);

  static void BindForProfile(
      ProfileIOS* profile,
      mojo::PendingReceiver<mojom::EmailAliasesService> receiver);

  explicit EmailAliasesServiceFactoryIOS(PassKey key);

  EmailAliasesServiceFactoryIOS(const EmailAliasesServiceFactoryIOS&) = delete;
  EmailAliasesServiceFactoryIOS& operator=(
      const EmailAliasesServiceFactoryIOS&) = delete;

 private:
  // TypedProfileKeyedServiceFactoryIOS:
  std::unique_ptr<KeyedService> BuildServiceInstanceFor(
      ProfileIOS& profile) const override;
};

}  // namespace email_aliases

#endif  // BRAVE_IOS_BROWSER_EMAIL_ALIASES_EMAIL_ALIASES_SERVICE_FACTORY_IOS_H_

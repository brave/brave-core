/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "components/component_updater/component_updater_service.h"

#include <algorithm>

#include "base/notreached.h"
#include "components/component_updater/component_installer.h"
#include "components/component_updater/component_updater_service_internal.h"

#include <components/component_updater/component_updater_service.cc>

namespace component_updater {

void CrxUpdateService::EnsureInstalled(const std::string& id,
                                       Callback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  std::optional<ComponentRegistration> component_registration =
      GetComponent(id);

  // If the component is not registered, return.
  if (!component_registration) {
    if (callback) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(std::move(callback),
                                    update_client::Error::INVALID_ARGUMENT));
    }
    return;
  }

  // If the component is already installed, return.
  if (component_registration->version != base::Version(kNullVersion)) {
    if (callback) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(std::move(callback), update_client::Error::NONE));
    }
    return;
  }

  RunAfterPartialPurges(
      std::vector<std::string>{id},
      base::BindOnce(&CrxUpdateService::EnsureInstalledAfterPurge,
                     weak_ptr_factory_.GetWeakPtr(), id, std::move(callback),
                     base::TimeTicks::Now()));
}

void CrxUpdateService::EnsureInstalledAfterPurge(const std::string& id,
                                                 Callback callback,
                                                 base::TimeTicks start_time) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  if (is_stopped_ || !GetComponent(id)) {
    if (callback) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(std::move(callback),
                         is_stopped_ ? update_client::Error::UPDATE_CANCELED
                                     : update_client::Error::INVALID_ARGUMENT));
    }
    return;
  }

  auto crx_data_callback = base::BindOnce(&CrxUpdateService::GetCrxComponents,
                                          weak_ptr_factory_.GetWeakPtr());

  auto update_complete_callback = base::BindOnce(
      &CrxUpdateService::OnUpdateComplete, weak_ptr_factory_.GetWeakPtr(),
      std::move(callback), start_time);

  update_client_->Install(id, std::move(crx_data_callback), {},
                          std::move(update_complete_callback));
}

void CrxUpdateService::OnDemandUpdate(const std::vector<std::string>& ids,
                                      Priority priority,
                                      Callback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  for (const auto& id : ids) {
    if (!GetComponent(id)) {
      if (callback) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(std::move(callback),
                                      update_client::Error::INVALID_ARGUMENT));
      }
      return;
    }
  }

  RunAfterPartialPurges(
      ids, base::BindOnce(&CrxUpdateService::OnDemandUpdateAfterPurge,
                          weak_ptr_factory_.GetWeakPtr(), ids, priority,
                          std::move(callback), base::TimeTicks::Now()));
}

void CrxUpdateService::OnDemandUpdateAfterPurge(
    const std::vector<std::string>& ids,
    Priority priority,
    Callback callback,
    base::TimeTicks start_time) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  if (is_stopped_ || !std::ranges::all_of(ids, [this](const std::string& id) {
        return GetComponent(id).has_value();
      })) {
    if (callback) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(std::move(callback),
                         is_stopped_ ? update_client::Error::UPDATE_CANCELED
                                     : update_client::Error::INVALID_ARGUMENT));
    }
    return;
  }

  auto crx_data_callback = base::BindOnce(&CrxUpdateService::GetCrxComponents,
                                          weak_ptr_factory_.GetWeakPtr());

  auto update_complete_callback = base::BindOnce(
      &CrxUpdateService::OnUpdateComplete, weak_ptr_factory_.GetWeakPtr(),
      std::move(callback), start_time);

  update_client_->Update(ids, std::move(crx_data_callback), {},
                         priority == Priority::FOREGROUND,
                         std::move(update_complete_callback));
}

void OnDemandUpdater::EnsureInstalled(const std::string& id,
                                      Callback callback) {
  NOTREACHED();
}

void OnDemandUpdater::OnDemandUpdate(const std::vector<std::string>& ids,
                                     Priority priority,
                                     Callback callback) {
  NOTREACHED();
}

}  // namespace component_updater

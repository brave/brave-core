// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ofac_regions/ofac_regions_component_installer.h"

#include <memory>
#include <utility>

#include "base/check_is_test.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/thread_pool.h"
#include "base/version.h"
#include "brave/components/brave_component_updater/browser/brave_on_demand_updater.h"
#include "brave/components/ofac_regions/ofac_regions_constants.h"
#include "brave/components/ofac_regions/ofac_regions_service.h"
#include "components/component_updater/component_updater_service.h"
#include "components/update_client/update_client_errors.h"

namespace ofac_regions {

namespace {

std::string ReadOfacRegionsFile(const base::FilePath& path) {
  std::string contents;
  if (!base::ReadFileToString(path, &contents)) {
    LOG(WARNING) << "Failed reading OFAC regions file from " << path.value();
    return {};
  }
  return contents;
}

void OnOfacRegionsFileRead(base::OnceClosure on_loaded_for_testing,
                           const std::string& json_data) {
  if (!json_data.empty() &&
      !OfacRegionsService::GetInstance()->UpdateFromJson(json_data)) {
    LOG(WARNING) << "Failed to parse OFAC regions component data";
  }

  if (on_loaded_for_testing) {
    CHECK_IS_TEST();
    std::move(on_loaded_for_testing).Run();
  }
}

}  // namespace

OfacRegionsComponentInstallerPolicy::OfacRegionsComponentInstallerPolicy() =
    default;

OfacRegionsComponentInstallerPolicy::~OfacRegionsComponentInstallerPolicy() =
    default;

bool OfacRegionsComponentInstallerPolicy::
    SupportsGroupPolicyEnabledComponentUpdates() const {
  return false;
}

bool OfacRegionsComponentInstallerPolicy::RequiresNetworkEncryption() const {
  return false;
}

update_client::CrxInstaller::Result
OfacRegionsComponentInstallerPolicy::OnCustomInstall(
    const base::DictValue& manifest,
    const base::FilePath& install_dir) {
  return update_client::CrxInstaller::Result(update_client::InstallError::NONE);
}

void OfacRegionsComponentInstallerPolicy::OnCustomUninstall() {}

bool OfacRegionsComponentInstallerPolicy::VerifyInstallation(
    const base::DictValue& manifest,
    const base::FilePath& install_dir) const {
  return base::PathExists(install_dir.AppendASCII(kOfacRegionsJsonFile));
}

void OfacRegionsComponentInstallerPolicy::ComponentReady(
    const base::Version& version,
    const base::FilePath& install_dir,
    base::DictValue manifest) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN,
       base::TaskPriority::BEST_EFFORT},
      base::BindOnce(&ReadOfacRegionsFile,
                     install_dir.AppendASCII(kOfacRegionsJsonFile)),
      base::BindOnce(&OnOfacRegionsFileRead,
                     std::move(on_file_loaded_for_testing_)));
}

base::FilePath OfacRegionsComponentInstallerPolicy::GetRelativeInstallDir()
    const {
  return base::FilePath::FromUTF8Unsafe(kOfacRegionsComponentId);
}

void OfacRegionsComponentInstallerPolicy::GetHash(
    std::vector<uint8_t>* hash) const {
  hash->assign(kOfacRegionsComponentPublicKeySHA256.begin(),
               kOfacRegionsComponentPublicKeySHA256.end());
}

std::string OfacRegionsComponentInstallerPolicy::GetName() const {
  return kOfacRegionsComponentName;
}

update_client::InstallerAttributes
OfacRegionsComponentInstallerPolicy::GetInstallerAttributes() const {
  return update_client::InstallerAttributes();
}

bool OfacRegionsComponentInstallerPolicy::IsBraveComponent() const {
  return true;
}

void OfacRegionsComponentInstallerPolicy::SetOnFileLoadedCallbackForTesting(
    base::OnceClosure callback) {
  CHECK_IS_TEST();
  on_file_loaded_for_testing_ = std::move(callback);
}

void RegisterOfacRegionsComponent(
    component_updater::ComponentUpdateService* cus) {
  if (!cus) {
    return;
  }

  auto installer = base::MakeRefCounted<component_updater::ComponentInstaller>(
      std::make_unique<OfacRegionsComponentInstallerPolicy>());
  installer->Register(
      cus, base::BindOnce([]() {
        brave_component_updater::BraveOnDemandUpdater::GetInstance()
            ->EnsureInstalled(kOfacRegionsComponentId);
      }));
}

}  // namespace ofac_regions

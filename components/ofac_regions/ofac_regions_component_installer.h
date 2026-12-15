// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_COMPONENT_INSTALLER_H_
#define BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_COMPONENT_INSTALLER_H_

#include <stdint.h>

#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/values.h"
#include "components/component_updater/component_installer.h"
#include "components/update_client/update_client.h"

namespace base {
class FilePath;
class Version;
}  // namespace base

namespace component_updater {
class ComponentUpdateService;
}  // namespace component_updater

namespace ofac_regions {

// Component installer policy for the Brave OFAC Regions data component.
class OfacRegionsComponentInstallerPolicy
    : public component_updater::ComponentInstallerPolicy {
 public:
  OfacRegionsComponentInstallerPolicy();
  ~OfacRegionsComponentInstallerPolicy() override;

  OfacRegionsComponentInstallerPolicy(
      const OfacRegionsComponentInstallerPolicy&) = delete;
  OfacRegionsComponentInstallerPolicy& operator=(
      const OfacRegionsComponentInstallerPolicy&) = delete;

  // component_updater::ComponentInstallerPolicy:
  bool SupportsGroupPolicyEnabledComponentUpdates() const override;
  bool RequiresNetworkEncryption() const override;
  update_client::CrxInstaller::Result OnCustomInstall(
      const base::DictValue& manifest,
      const base::FilePath& install_dir) override;
  void OnCustomUninstall() override;
  bool VerifyInstallation(const base::DictValue& manifest,
                          const base::FilePath& install_dir) const override;
  void ComponentReady(const base::Version& version,
                      const base::FilePath& install_dir,
                      base::DictValue manifest) override;
  base::FilePath GetRelativeInstallDir() const override;
  void GetHash(std::vector<uint8_t>* hash) const override;
  std::string GetName() const override;
  update_client::InstallerAttributes GetInstallerAttributes() const override;
  bool IsBraveComponent() const override;

  // Sets a callback invoked after `ComponentReady` finishes reading and
  // applying the component file.
  void SetOnFileLoadedCallbackForTesting(base::OnceClosure callback);

 private:
  base::OnceClosure on_file_loaded_for_testing_;
};

// Registers the OFAC regions component with the component updater.
void RegisterOfacRegionsComponent(
    component_updater::ComponentUpdateService* cus);

}  // namespace ofac_regions

#endif  // BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_COMPONENT_INSTALLER_H_

/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_SPONSORED_CONTENT_SPONSORED_CONTENT_SERVICE_OBSERVER_H_
#define BRAVE_COMPONENTS_SPONSORED_CONTENT_SPONSORED_CONTENT_SERVICE_OBSERVER_H_

#include "base/observer_list_types.h"
#include "base/types/optional_ref.h"

namespace base {
class DictValue;
class FilePath;
}  // namespace base

namespace sponsored_content {

// `dict` is empty when the file is missing or unreadable. Treat that as no
// content, rather than keeping whatever content was there before.
class SponsoredContentServiceObserver : public base::CheckedObserver {
 public:
  // Called when the component is unregistered.
  virtual void OnSponsoredContentComponentDidUnregister() {}

  // Called when `campaigns.json` updates.
  virtual void OnSponsoredNewTabTakeoverContentDidUpdate(
      const base::FilePath& installed_dir,
      base::optional_ref<const base::DictValue> dict) {}

  // Called when `tiles.json` updates.
  virtual void OnSponsoredSiteContentDidUpdate(
      const base::FilePath& installed_dir,
      base::optional_ref<const base::DictValue> dict) {}

  // Called when `conversion-config.json` updates.
  virtual void OnSponsoredConversionConfigContentDidUpdate(
      const base::FilePath& installed_dir,
      base::optional_ref<const base::DictValue> dict) {}

 protected:
  ~SponsoredContentServiceObserver() override = default;
};

}  // namespace sponsored_content

#endif  // BRAVE_COMPONENTS_SPONSORED_CONTENT_SPONSORED_CONTENT_SERVICE_OBSERVER_H_

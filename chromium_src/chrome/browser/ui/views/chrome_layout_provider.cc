// Copyright (c) 2019 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at http://mozilla.org/MPL/2.0/.

#include <memory>

#include "ui/views/layout/layout_provider.h"

namespace brave {

// Forward declaration of the factory function. This let upstream code avoid
// dependency to Brave target directly, and will be resolved in link time.
// The factory function is in brave_layout_provider.{h,cc}
std::unique_ptr<views::LayoutProvider> CreateBraveLayoutProvider();

}  // namespace brave

#include <chrome/browser/ui/views/chrome_layout_provider.cc>

/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_WIN_SECURE_DIRECTORY_WIN_INTERNAL_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_WIN_SECURE_DIRECTORY_WIN_INTERNAL_H_

namespace base {
class FilePath;
namespace win {
class Sid;
}  // namespace win
}  // namespace base

namespace brave_vpn::v2::internal {

// Implements DirectoryScope::kSystem. New directories belong to |owner|, which
// is also trusted as the owner of existing ones. That is Administrators except
// in tests, which pass their own user because they may not run elevated.
[[nodiscard]] bool PrepareSystemDirectory(const base::FilePath& path,
                                          const base::win::Sid& owner);

}  // namespace brave_vpn::v2::internal

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_WIN_SECURE_DIRECTORY_WIN_INTERNAL_H_

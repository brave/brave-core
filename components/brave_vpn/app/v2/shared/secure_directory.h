/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_SECURE_DIRECTORY_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_SECURE_DIRECTORY_H_

namespace base {
class FilePath;
}  // namespace base

namespace brave_vpn::v2 {

// Who owns the data in a directory, and so who may access it.
enum class DirectoryScope {
  // The current user, for data in their own profile.
  kUser,
  // The system, for machine-wide data that ordinary users must not access.
  kSystem,
};

// Makes sure that the directory at |path| exists and is private to its owner.
// Call at every start, before using the directory. |path| must be absolute.
// Blocks. Returns false, with the reason logged, if the directory must not be
// used.
//
// - kUser creates |path| and any missing parents. On macOS and Linux it also
//   sets the mode to 0700, but only logs a warning if that fails.
// - kSystem needs root, SYSTEM or an elevated administrator. It creates |path|
//   and its parent if missing, and restricts |path| to root, or to SYSTEM and
//   Administrators. The parent's permissions are left alone. If |path| or its
//   parent is a link or controlled by an ordinary user, it is renamed aside and
//   replaced on Windows, and an error elsewhere.
[[nodiscard]] bool PrepareSecureDirectory(const base::FilePath& path,
                                          DirectoryScope scope);

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_SECURE_DIRECTORY_H_

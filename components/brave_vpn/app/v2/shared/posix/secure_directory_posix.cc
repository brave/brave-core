/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/secure_directory.h"

#include <unistd.h>

#include "base/check.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/logging.h"

namespace brave_vpn::v2 {
namespace {
constexpr int kPrivateDirectoryMode = base::FILE_PERMISSION_USER_MASK;

// For a new parent directory, which other software may need to enter.
constexpr int kSharedDirectoryMode = base::FILE_PERMISSION_USER_MASK |
                                     base::FILE_PERMISSION_READ_BY_GROUP |
                                     base::FILE_PERMISSION_EXECUTE_BY_GROUP |
                                     base::FILE_PERMISSION_READ_BY_OTHERS |
                                     base::FILE_PERMISSION_EXECUTE_BY_OTHERS;

bool CreateDirectoryOrLog(const base::FilePath& path) {
  base::File::Error error = base::File::FILE_OK;
  if (!base::CreateDirectoryAndGetError(path, &error)) {
    LOG(ERROR) << "Could not create " << path << ": "
               << base::File::ErrorToString(error);
    return false;
  }
  return true;
}

// Returns true if |path| is not a symlink, is owned by this process's user, and
// is not writable by others.
bool IsControlledByCurrentUser(const base::FilePath& path) {
  if (!base::VerifyPathControlledByUser(path, path, ::geteuid(),
                                        /*group_gids=*/{})) {
    LOG(ERROR) << path << " must be owned by uid " << ::geteuid()
               << ", must not be a symlink, and must not be writable by others";
    return false;
  }
  return true;
}

bool PrepareUserDirectory(const base::FilePath& path) {
  if (!CreateDirectoryOrLog(path)) {
    return false;
  }
  // Setting the mode would follow the symlink and change its target.
  if (base::IsLink(path)) {
    LOG(WARNING) << path << " is a symlink, leaving the mode of its target";
    return true;
  }
  if (!base::SetPosixFilePermissions(path, kPrivateDirectoryMode)) {
    PLOG(WARNING) << "Could not make " << path << " private";
  }
  return true;
}

bool PrepareSystemDirectory(const base::FilePath& path) {
  // Created separately, because base::CreateDirectory() would make it private.
  const base::FilePath parent = path.DirName();
  if (!base::PathExists(parent)) {
    if (!CreateDirectoryOrLog(parent)) {
      return false;
    }
    if (!base::SetPosixFilePermissions(parent, kSharedDirectoryMode)) {
      PLOG(ERROR) << "Could not set the mode of " << parent;
      return false;
    }
  }

  // Whoever controls the parent can replace the directory at any time.
  if (!IsControlledByCurrentUser(parent)) {
    return false;
  }

  if (!CreateDirectoryOrLog(path)) {
    return false;
  }
  // Must come before setting the mode, which follows symlinks.
  if (base::IsLink(path)) {
    LOG(ERROR) << path << " must not be a symlink";
    return false;
  }
  if (!base::SetPosixFilePermissions(path, kPrivateDirectoryMode)) {
    PLOG(ERROR) << "Could not make " << path << " private";
    return false;
  }
  return IsControlledByCurrentUser(path);
}
}  // namespace

bool PrepareSecureDirectory(const base::FilePath& path, DirectoryScope scope) {
  CHECK(path.IsAbsolute());

  switch (scope) {
    case DirectoryScope::kUser:
      return PrepareUserDirectory(path);
    case DirectoryScope::kSystem:
      return PrepareSystemDirectory(path);
  }
}

}  // namespace brave_vpn::v2

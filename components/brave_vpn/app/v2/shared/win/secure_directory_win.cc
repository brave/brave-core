/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/secure_directory.h"

#include <windows.h>

#include <optional>

#include "base/check.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/threading/scoped_blocking_call.h"
#include "base/types/expected.h"
#include "base/uuid.h"
#include "base/win/access_control_list.h"
#include "base/win/scoped_handle.h"
#include "base/win/security_descriptor.h"
#include "base/win/sid.h"
#include "brave/components/brave_vpn/app/v2/shared/win/secure_directory_win_internal.h"

// Based on SecureCreateDirectory() in Chrome's credential provider, which
// components cannot depend on. Unlike that, also checks the owner of the
// parent, and replaces an untrusted directory instead of failing.

namespace brave_vpn::v2 {
namespace {
enum class CreateResult { kCreated, kAlreadyExists, kFailed };

enum class OpenError {
  // Not a directory, or one that an ordinary user may control.
  kUntrusted,
  // Could not tell. Kept apart from kUntrusted so that a passing error does not
  // make the helper abandon its own data.
  kFailed,
};

bool IsTrustedOwner(const base::win::Sid& sid, const base::win::Sid& owner) {
  return sid == owner ||
         sid == base::win::Sid(base::win::WellKnownSid::kLocalSystem) ||
         sid == base::win::Sid(base::win::WellKnownSid::kBuiltinAdministrators);
}

// Creates a directory with the security of |descriptor| in a single step.
CreateResult CreateDirectoryWithSecurity(
    const base::FilePath& path,
    const base::win::SecurityDescriptor& descriptor) {
  const std::optional<base::win::SecurityDescriptor::SelfRelative>
      self_relative = descriptor.ToSelfRelative();
  if (!self_relative) {
    PLOG(ERROR) << "Could not convert the security descriptor for " << path;
    return CreateResult::kFailed;
  }
  SECURITY_ATTRIBUTES attributes = {
      .nLength = sizeof(attributes),
      .lpSecurityDescriptor = self_relative->get(),
      .bInheritHandle = FALSE,
  };
  if (::CreateDirectoryW(path.value().c_str(), &attributes)) {
    return CreateResult::kCreated;
  }
  // Also the error for a file or a dangling junction.
  if (::GetLastError() == ERROR_ALREADY_EXISTS) {
    return CreateResult::kAlreadyExists;
  }
  PLOG(ERROR) << "Could not create " << path;
  return CreateResult::kFailed;
}

// Opens |path| if it is a real directory owned by |owner|, SYSTEM or
// Administrators. Checks the handle rather than the path to avoid races.
base::expected<base::win::ScopedHandle, OpenError> OpenTrustedDirectory(
    const base::FilePath& path,
    DWORD desired_access,
    const base::win::Sid& owner) {
  // The flags open a link itself rather than its target, and allow directories.
  base::win::ScopedHandle handle(
      ::CreateFileW(path.value().c_str(),
                    desired_access | READ_CONTROL | FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    /*lpSecurityAttributes=*/nullptr, OPEN_EXISTING,
                    FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
                    /*hTemplateFile=*/nullptr));
  if (!handle.is_valid()) {
    // The helper is in Administrators, so a trusted owner implies access.
    const bool access_denied = ::GetLastError() == ERROR_ACCESS_DENIED;
    PLOG(ERROR) << "Could not open existing " << path;
    return base::unexpected(access_denied ? OpenError::kUntrusted
                                          : OpenError::kFailed);
  }

  BY_HANDLE_FILE_INFORMATION info = {};
  if (!::GetFileInformationByHandle(handle.get(), &info)) {
    PLOG(ERROR) << "Could not read the attributes of " << path;
    return base::unexpected(OpenError::kFailed);
  }
  if (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
      (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
    LOG(WARNING) << path << " is a file, a junction or a symlink";
    return base::unexpected(OpenError::kUntrusted);
  }

  // Taking over someone else's directory is not enough, because handles that
  // they opened earlier keep their access.
  const std::optional<base::win::SecurityDescriptor> descriptor =
      base::win::SecurityDescriptor::FromHandle(
          handle.get(), base::win::SecurityObjectType::kFile,
          OWNER_SECURITY_INFORMATION);
  if (!descriptor || !descriptor->owner()) {
    PLOG(ERROR) << "Could not read the owner of " << path;
    return base::unexpected(OpenError::kFailed);
  }
  if (!IsTrustedOwner(*descriptor->owner(), owner)) {
    LOG(WARNING) << path << " is not owned by SYSTEM or Administrators";
    return base::unexpected(OpenError::kUntrusted);
  }
  return handle;
}

// Renames what is at |path|. Deleting it is not safe, because its owner could
// swap in junctions meanwhile and make SYSTEM delete other files.
bool MoveAside(const base::FilePath& path) {
  const base::FilePath new_path = path.AddExtensionASCII(base::StrCat(
      {"untrusted-", base::Uuid::GenerateRandomV4().AsLowercaseString()}));
  // Not base::Move(), which may fall back to copying and deleting.
  if (!::MoveFileExW(path.value().c_str(), new_path.value().c_str(),
                     /*dwFlags=*/0)) {
    PLOG(ERROR) << "Could not rename untrusted " << path;
    return false;
  }
  LOG(WARNING) << "Renamed untrusted " << path << " to " << new_path;
  return true;
}

// Makes sure that |path| is a directory that only trusted accounts control, and
// that it has the DACL of |descriptor|, if any.
bool EnsureTrustedDirectory(const base::FilePath& path,
                            const base::win::SecurityDescriptor& descriptor,
                            const base::win::Sid& owner) {
  CreateResult result = CreateDirectoryWithSecurity(path, descriptor);
  if (result != CreateResult::kAlreadyExists) {
    return result == CreateResult::kCreated;
  }

  const base::expected<base::win::ScopedHandle, OpenError> directory =
      OpenTrustedDirectory(path, descriptor.dacl() ? WRITE_DAC : 0, owner);
  if (directory.has_value()) {
    if (!descriptor.dacl()) {
      return true;
    }
    // Also updates the files inside, except for permissions set on a file
    // itself. Only an administrator could have let others add such files.
    if (!descriptor.WriteToHandle(directory->get(),
                                  base::win::SecurityObjectType::kFile,
                                  DACL_SECURITY_INFORMATION)) {
      PLOG(ERROR) << "Could not set the permissions of " << path;
      return false;
    }
    return true;
  }

  if (directory.error() == OpenError::kFailed || !MoveAside(path)) {
    return false;
  }
  result = CreateDirectoryWithSecurity(path, descriptor);
  if (result == CreateResult::kAlreadyExists) {
    LOG(ERROR) << path << " was created again by someone else";
  }
  return result == CreateResult::kCreated;
}

bool PrepareUserDirectory(const base::FilePath& path) {
  base::File::Error error = base::File::FILE_OK;
  if (!base::CreateDirectoryAndGetError(path, &error)) {
    LOG(ERROR) << "Could not create " << path << ": "
               << base::File::ErrorToString(error);
    return false;
  }
  return true;
}
}  // namespace

namespace internal {

bool PrepareSystemDirectory(const base::FilePath& path,
                            const base::win::Sid& owner) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);

  // The owner of the parent could replace the directory. Others cannot: what
  // the parent inherits from %ProgramData% only lets them add their own.
  base::win::SecurityDescriptor parent_descriptor;
  parent_descriptor.set_owner(owner);
  if (!EnsureTrustedDirectory(path.DirName(), parent_descriptor, owner)) {
    return false;
  }

  base::win::SecurityDescriptor descriptor;
  descriptor.set_owner(owner);
  // Don't inherit anything from the parent.
  descriptor.set_dacl_protected(true);
  for (const base::win::WellKnownSid sid :
       {base::win::WellKnownSid::kLocalSystem,
        base::win::WellKnownSid::kBuiltinAdministrators}) {
    if (!descriptor.SetDaclEntry(sid, base::win::SecurityAccessMode::kGrant,
                                 FILE_ALL_ACCESS,
                                 CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE)) {
      PLOG(ERROR) << "Could not build the permissions for " << path;
      return false;
    }
  }
  return EnsureTrustedDirectory(path, descriptor, owner);
}

}  // namespace internal

bool PrepareSecureDirectory(const base::FilePath& path, DirectoryScope scope) {
  CHECK(path.IsAbsolute());

  switch (scope) {
    case DirectoryScope::kUser:
      return PrepareUserDirectory(path);
    case DirectoryScope::kSystem:
      return internal::PrepareSystemDirectory(
          path,
          base::win::Sid(base::win::WellKnownSid::kBuiltinAdministrators));
  }
}

}  // namespace brave_vpn::v2

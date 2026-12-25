/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/secure_directory.h"

#include <windows.h>

#include <shlobj.h>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/strcat.h"
#include "base/test/file_path_reparse_point_win.h"
#include "base/test/test_file_util.h"
#include "base/win/access_token.h"
#include "base/win/security_descriptor.h"
#include "base/win/security_util.h"
#include "base/win/sid.h"
#include "brave/components/brave_vpn/app/v2/shared/win/secure_directory_win_internal.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {
namespace {
std::vector<base::win::Sid> MakeSidVector(const base::win::Sid& sid) {
  std::vector<base::win::Sid> sids;
  sids.push_back(sid.Clone());
  return sids;
}

bool IsOwnedBy(const base::FilePath& path, const base::win::Sid& sid) {
  const std::optional<base::win::SecurityDescriptor> descriptor =
      base::win::SecurityDescriptor::FromFile(path, OWNER_SECURITY_INFORMATION);
  return descriptor && descriptor->owner() && *descriptor->owner() == sid;
}

bool SetOwner(const base::FilePath& path, const base::win::Sid& sid) {
  base::win::SecurityDescriptor descriptor;
  descriptor.set_owner(sid);
  return descriptor.WriteToFile(path, OWNER_SECURITY_INFORMATION);
}

// Expects that only SYSTEM and Administrators have access, and that nothing is
// inherited.
void ExpectRestricted(const base::FilePath& path) {
  const std::wstring dacl = base::GetFileDacl(path);
  SCOPED_TRACE(dacl);
  EXPECT_TRUE(dacl.starts_with(L"D:P"));
  EXPECT_TRUE(dacl.contains(L"(A;OICI;FA;;;SY)"));
  EXPECT_TRUE(dacl.contains(L"(A;OICI;FA;;;BA)"));
  EXPECT_EQ(std::ranges::count(dacl, L'('), 2);
}

// Returns what was renamed to make room for |path|.
std::vector<base::FilePath> GetMovedAside(const base::FilePath& path) {
  std::vector<base::FilePath> result;
  base::FileEnumerator enumerator(
      path.DirName(), /*recursive=*/false,
      base::FileEnumerator::FILES | base::FileEnumerator::DIRECTORIES,
      base::StrCat({path.BaseName().value(), L".untrusted-*"}));
  for (base::FilePath entry = enumerator.Next(); !entry.empty();
       entry = enumerator.Next()) {
    result.push_back(std::move(entry));
  }
  return result;
}
}  // namespace

// Trusts the test's own user as the owner, which does not need elevation.
class SecureDirectoryWinTest : public testing::Test {
 protected:
  void SetUp() override {
    std::optional<base::win::AccessToken> token =
        base::win::AccessToken::FromCurrentProcess();
    ASSERT_TRUE(token);
    user_ = token->User();
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    parent_ = temp_dir_.GetPath().Append(L"BraveSoftware");
    path_ = parent_.Append(L"BraveVpnTestApp");
  }

  void TearDown() override {
    // Lets the temporary directory be deleted.
    AllowUserAccess();
  }

  bool Prepare() { return internal::PrepareSystemDirectory(path_, *user_); }

  // Lets a test that is not elevated look inside the restricted directory.
  void AllowUserAccess() {
    if (base::DirectoryExists(path_)) {
      EXPECT_TRUE(base::win::GrantAccessToPath(
          path_, MakeSidVector(*user_), FILE_ALL_ACCESS,
          CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE));
    }
  }

  std::optional<base::win::Sid> user_;
  base::ScopedTempDir temp_dir_;
  base::FilePath parent_;
  base::FilePath path_;
};

TEST_F(SecureDirectoryWinTest, NewDirectoryIsRestricted) {
  EXPECT_TRUE(Prepare());
  EXPECT_TRUE(IsOwnedBy(path_, *user_));
  ExpectRestricted(path_);
}

TEST_F(SecureDirectoryWinTest, NewParentInheritsPermissions) {
  EXPECT_TRUE(Prepare());
  EXPECT_TRUE(IsOwnedBy(parent_, *user_));

  const std::wstring dacl = base::GetFileDacl(parent_);
  SCOPED_TRACE(dacl);
  EXPECT_FALSE(dacl.starts_with(L"D:P"));
  // Marks inherited entries.
  EXPECT_TRUE(dacl.contains(L"ID;"));
}

TEST_F(SecureDirectoryWinTest, SecondCallKeepsDirectory) {
  ASSERT_TRUE(Prepare());
  AllowUserAccess();
  const base::FilePath file = path_.Append(L"file");
  ASSERT_TRUE(base::WriteFile(file, "data"));

  EXPECT_TRUE(Prepare());
  ExpectRestricted(path_);
  EXPECT_TRUE(GetMovedAside(path_).empty());
  AllowUserAccess();
  EXPECT_TRUE(base::PathExists(file));
}

TEST_F(SecureDirectoryWinTest, LoosePermissionsAreCorrected) {
  ASSERT_TRUE(base::CreateDirectory(path_));
  const base::FilePath file = path_.Append(L"file");
  ASSERT_TRUE(base::WriteFile(file, "data"));
  ASSERT_TRUE(base::win::GrantAccessToPath(
      path_,
      base::win::Sid::FromKnownSidVector(
          {base::win::WellKnownSid::kBuiltinUsers}),
      FILE_GENERIC_READ, CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE));
  ASSERT_TRUE(base::GetFileDacl(file).contains(L";;;BU)"));

  EXPECT_TRUE(Prepare());
  ExpectRestricted(path_);
  // The file had inherited the access.
  const std::wstring file_dacl = base::GetFileDacl(file);
  EXPECT_FALSE(file_dacl.empty());
  EXPECT_FALSE(file_dacl.contains(L";;;BU)")) << file_dacl;
  EXPECT_TRUE(GetMovedAside(path_).empty());
  AllowUserAccess();
  EXPECT_TRUE(base::PathExists(file));
}

TEST_F(SecureDirectoryWinTest, JunctionIsMovedAside) {
  const base::FilePath target = temp_dir_.GetPath().Append(L"target");
  ASSERT_TRUE(base::CreateDirectory(target));
  const std::wstring target_dacl = base::GetFileDacl(target);
  ASSERT_TRUE(base::CreateDirectory(path_));
  std::optional<base::test::FilePathReparsePoint> junction =
      base::test::FilePathReparsePoint::Create(path_, target);
  ASSERT_TRUE(junction);

  EXPECT_TRUE(Prepare());
  EXPECT_FALSE(base::IsLink(path_));
  ExpectRestricted(path_);
  EXPECT_EQ(base::GetFileDacl(target), target_dacl);
  const std::vector<base::FilePath> moved = GetMovedAside(path_);
  ASSERT_EQ(moved.size(), 1u);
  EXPECT_TRUE(base::IsLink(moved[0]));
}

TEST_F(SecureDirectoryWinTest, JunctionAsParentIsMovedAside) {
  const base::FilePath target = temp_dir_.GetPath().Append(L"target");
  ASSERT_TRUE(base::CreateDirectory(target));
  ASSERT_TRUE(base::CreateDirectory(parent_));
  std::optional<base::test::FilePathReparsePoint> junction =
      base::test::FilePathReparsePoint::Create(parent_, target);
  ASSERT_TRUE(junction);

  EXPECT_TRUE(Prepare());
  EXPECT_FALSE(base::IsLink(parent_));
  ExpectRestricted(path_);
  EXPECT_TRUE(base::IsDirectoryEmpty(target));
  EXPECT_EQ(GetMovedAside(parent_).size(), 1u);
}

TEST_F(SecureDirectoryWinTest, FileInTheWayIsMovedAside) {
  ASSERT_TRUE(base::CreateDirectory(parent_));
  ASSERT_TRUE(base::WriteFile(path_, "data"));

  EXPECT_TRUE(Prepare());
  ExpectRestricted(path_);
  const std::vector<base::FilePath> moved = GetMovedAside(path_);
  ASSERT_EQ(moved.size(), 1u);
  std::string contents;
  EXPECT_TRUE(base::ReadFileToString(moved[0], &contents));
  EXPECT_EQ(contents, "data");
}

TEST_F(SecureDirectoryWinTest, FailsIfRenameIsBlocked) {
  ASSERT_TRUE(base::CreateDirectory(parent_));
  ASSERT_TRUE(base::WriteFile(path_, "data"));
  // Blocks the rename, because it does not share the file for deletion.
  base::File blocker(path_, base::File::FLAG_OPEN | base::File::FLAG_READ);
  ASSERT_TRUE(blocker.IsValid());

  EXPECT_FALSE(Prepare());
  EXPECT_FALSE(base::DirectoryExists(path_));
  EXPECT_TRUE(base::PathExists(path_));
  EXPECT_TRUE(GetMovedAside(path_).empty());
}

TEST_F(SecureDirectoryWinTest, FailsIfParentCannotBeCreated) {
  path_ = temp_dir_.GetPath()
              .Append(L"missing")
              .Append(L"BraveSoftware")
              .Append(L"BraveVpnTestApp");
  EXPECT_FALSE(Prepare());
}

// Trusts Administrators as the owner, like the helper does. The test's own user
// counts as an ordinary one here.
class SecureDirectoryWinElevatedTest : public SecureDirectoryWinTest {
 protected:
  void SetUp() override {
    if (!::IsUserAnAdmin()) {
      GTEST_SKIP() << "Needs an elevated process";
    }
    SecureDirectoryWinTest::SetUp();
    if (HasFatalFailure()) {
      return;
    }
    if (*user_ == base::win::Sid(base::win::WellKnownSid::kLocalSystem)) {
      GTEST_SKIP() << "Needs a user other than SYSTEM";
    }
  }

  void TearDown() override {
    if (user_) {
      SecureDirectoryWinTest::TearDown();
    }
  }

  const base::win::Sid administrators_{
      base::win::WellKnownSid::kBuiltinAdministrators};
};

TEST_F(SecureDirectoryWinElevatedTest, AdministratorsOwnNewDirectories) {
  EXPECT_TRUE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
  EXPECT_TRUE(IsOwnedBy(parent_, administrators_));
  EXPECT_TRUE(IsOwnedBy(path_, administrators_));
  ExpectRestricted(path_);
}

TEST_F(SecureDirectoryWinElevatedTest, DirectoryOwnedByUserIsMovedAside) {
  ASSERT_TRUE(base::CreateDirectory(path_));
  ASSERT_TRUE(base::WriteFile(path_.Append(L"file"), "data"));
  ASSERT_TRUE(SetOwner(parent_, administrators_));
  ASSERT_TRUE(SetOwner(path_, *user_));

  EXPECT_TRUE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
  EXPECT_TRUE(IsOwnedBy(path_, administrators_));
  ExpectRestricted(path_);
  EXPECT_TRUE(base::IsDirectoryEmpty(path_));
  const std::vector<base::FilePath> moved = GetMovedAside(path_);
  ASSERT_EQ(moved.size(), 1u);
  EXPECT_TRUE(IsOwnedBy(moved[0], *user_));
  EXPECT_TRUE(base::PathExists(moved[0].Append(L"file")));
}

// The owner of the parent could have replaced even a directory that the helper
// created.
TEST_F(SecureDirectoryWinElevatedTest, ParentOwnedByUserIsMovedAside) {
  ASSERT_TRUE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
  ASSERT_TRUE(SetOwner(parent_, *user_));

  EXPECT_TRUE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
  EXPECT_TRUE(IsOwnedBy(parent_, administrators_));
  ExpectRestricted(path_);
  const std::vector<base::FilePath> moved = GetMovedAside(parent_);
  ASSERT_EQ(moved.size(), 1u);
  EXPECT_TRUE(base::DirectoryExists(moved[0].Append(path_.BaseName())));
}

}  // namespace brave_vpn::v2

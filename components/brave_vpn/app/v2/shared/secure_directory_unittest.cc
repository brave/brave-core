/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/secure_directory.h"

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/test/gtest_util.h"
#include "build/build_config.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {

class SecureDirectoryTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    parent_ = temp_dir_.GetPath().Append(FILE_PATH_LITERAL("BraveSoftware"));
    path_ = parent_.Append(FILE_PATH_LITERAL("BraveVpnTestApp"));
  }

  base::ScopedTempDir temp_dir_;
  base::FilePath parent_;
  base::FilePath path_;
};

TEST_F(SecureDirectoryTest, UserScopeCreatesDirectoryAndParents) {
  EXPECT_TRUE(PrepareSecureDirectory(path_, DirectoryScope::kUser));
  EXPECT_TRUE(base::DirectoryExists(path_));
}

TEST_F(SecureDirectoryTest, UserScopeKeepsExistingContents) {
  ASSERT_TRUE(base::CreateDirectory(path_));
  const base::FilePath file = path_.Append(FILE_PATH_LITERAL("file"));
  ASSERT_TRUE(base::WriteFile(file, "data"));

  EXPECT_TRUE(PrepareSecureDirectory(path_, DirectoryScope::kUser));
  EXPECT_TRUE(base::PathExists(file));
}

TEST_F(SecureDirectoryTest, UserScopeFailsWithExistingFile) {
  ASSERT_TRUE(base::CreateDirectory(parent_));
  ASSERT_TRUE(base::WriteFile(path_, "data"));

  EXPECT_FALSE(PrepareSecureDirectory(path_, DirectoryScope::kUser));
  EXPECT_TRUE(base::PathExists(path_));
}

TEST(SecureDirectoryDeathTest, RelativePathChecks) {
  const base::FilePath relative(FILE_PATH_LITERAL("BraveVpnTestApp"));
  EXPECT_CHECK_DEATH(
      (void)PrepareSecureDirectory(relative, DirectoryScope::kUser));
  EXPECT_CHECK_DEATH(
      (void)PrepareSecureDirectory(relative, DirectoryScope::kSystem));
}

// kSystem expects the process's own user to be the owner, so these tests do not
// need root.
#if BUILDFLAG(IS_POSIX)

namespace {
int GetMode(const base::FilePath& path) {
  int mode = 0;
  return base::GetPosixFilePermissions(path, &mode) ? mode : -1;
}
}  // namespace

class SecureDirectoryPosixTest
    : public SecureDirectoryTest,
      public testing::WithParamInterface<DirectoryScope> {};

INSTANTIATE_TEST_SUITE_P(,
                         SecureDirectoryPosixTest,
                         testing::Values(DirectoryScope::kUser,
                                         DirectoryScope::kSystem),
                         [](const auto& info) {
                           return info.param == DirectoryScope::kUser
                                      ? "User"
                                      : "System";
                         });

TEST_P(SecureDirectoryPosixTest, NewDirectoryIsPrivate) {
  EXPECT_TRUE(PrepareSecureDirectory(path_, GetParam()));
  EXPECT_EQ(GetMode(path_), 0700);
}

TEST_P(SecureDirectoryPosixTest, ExistingDirectoryBecomesPrivate) {
  ASSERT_TRUE(base::CreateDirectory(path_));
  const base::FilePath file = path_.Append("file");
  ASSERT_TRUE(base::WriteFile(file, "data"));
  // Writable by others, which must be corrected rather than refused.
  ASSERT_TRUE(base::SetPosixFilePermissions(path_, 0777));

  EXPECT_TRUE(PrepareSecureDirectory(path_, GetParam()));
  EXPECT_EQ(GetMode(path_), 0700);
  EXPECT_TRUE(base::PathExists(file));
}

TEST_F(SecureDirectoryTest, UserScopeLeavesSymlinkTargetAlone) {
  const base::FilePath target = temp_dir_.GetPath().Append("target");
  ASSERT_TRUE(base::CreateDirectory(target));
  ASSERT_TRUE(base::SetPosixFilePermissions(target, 0755));
  ASSERT_TRUE(base::CreateDirectory(parent_));
  ASSERT_TRUE(base::CreateSymbolicLink(target, path_));

  EXPECT_TRUE(PrepareSecureDirectory(path_, DirectoryScope::kUser));
  EXPECT_EQ(GetMode(target), 0755);
}

TEST_F(SecureDirectoryTest, SystemScopeRefusesSymlink) {
  const base::FilePath target = temp_dir_.GetPath().Append("target");
  ASSERT_TRUE(base::CreateDirectory(target));
  ASSERT_TRUE(base::SetPosixFilePermissions(target, 0755));
  ASSERT_TRUE(base::CreateDirectory(parent_));
  ASSERT_TRUE(base::CreateSymbolicLink(target, path_));

  EXPECT_FALSE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
  EXPECT_EQ(GetMode(target), 0755);
}

TEST_F(SecureDirectoryTest, SystemScopeRefusesSymlinkAsParent) {
  const base::FilePath target = temp_dir_.GetPath().Append("target");
  ASSERT_TRUE(base::CreateDirectory(target));
  ASSERT_TRUE(base::CreateSymbolicLink(target, parent_));

  EXPECT_FALSE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
  EXPECT_TRUE(base::IsDirectoryEmpty(target));
}

TEST_F(SecureDirectoryTest, SystemScopeFailsWithExistingFile) {
  ASSERT_TRUE(base::CreateDirectory(parent_));
  ASSERT_TRUE(base::WriteFile(path_, "data"));

  EXPECT_FALSE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
  EXPECT_TRUE(base::PathExists(path_));
}

TEST_F(SecureDirectoryTest, SystemScopeCreatesParentThatOthersCanEnter) {
  EXPECT_TRUE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
  EXPECT_EQ(GetMode(parent_), 0755);
}

TEST_F(SecureDirectoryTest, SystemScopeKeepsModeOfExistingParent) {
  ASSERT_TRUE(base::CreateDirectory(parent_));
  ASSERT_TRUE(base::SetPosixFilePermissions(parent_, 0711));

  EXPECT_TRUE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
  EXPECT_EQ(GetMode(parent_), 0711);
}

TEST_F(SecureDirectoryTest, SystemScopeRefusesParentWritableByOthers) {
  ASSERT_TRUE(base::CreateDirectory(parent_));
  for (const int mode : {0775, 0757}) {
    SCOPED_TRACE(mode);
    ASSERT_TRUE(base::SetPosixFilePermissions(parent_, mode));

    EXPECT_FALSE(PrepareSecureDirectory(path_, DirectoryScope::kSystem));
    EXPECT_FALSE(base::PathExists(path_));
    EXPECT_EQ(GetMode(parent_), mode);
  }
}

#endif  // BUILDFLAG(IS_POSIX)

}  // namespace brave_vpn::v2

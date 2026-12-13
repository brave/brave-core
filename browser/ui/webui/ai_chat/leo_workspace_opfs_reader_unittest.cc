// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/leo_workspace_opfs_reader.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/scoped_temp_dir.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "base/test/test_future.h"
#include "base/uuid.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/permissions/chrome_permissions_client.h"
#include "chrome/test/base/testing_profile.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/browser_task_environment.h"
#include "storage/browser/file_system/external_mount_points.h"
#include "storage/browser/file_system/file_system_backend.h"
#include "storage/browser/file_system/file_system_context.h"
#include "storage/browser/file_system/file_system_options.h"
#include "storage/browser/file_system/file_system_url.h"
#include "storage/browser/file_system/open_file_system_mode.h"
#include "storage/browser/test/async_file_test_helper.h"
#include "storage/browser/test/mock_quota_manager.h"
#include "storage/browser/test/mock_quota_manager_proxy.h"
#include "storage/browser/test/mock_special_storage_policy.h"
#include "storage/common/file_system/file_system_types.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/storage_key/storage_key.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace ai_chat {

namespace {

using storage::AsyncFileTestHelper;
using ::testing::ElementsAre;
using ::testing::Optional;

constexpr int64_t kMaxSize = 1024;

// chrome-untrusted://<id>.leo-workspace/
GURL WorkspacePageUrl(std::string_view id) {
  return GURL(base::StrCat({content::kChromeUIUntrustedScheme,
                            url::kStandardSchemeSeparator, id,
                            kAIChatLeoWorkspaceUIHostSuffix, "/"}));
}

blink::StorageKey WorkspaceStorageKey(std::string_view id) {
  return blink::StorageKey::CreateFirstParty(
      url::Origin::Create(WorkspacePageUrl(id)));
}

std::string NewWorkspaceId() {
  return base::Uuid::GenerateRandomV4().AsLowercaseString();
}

std::optional<std::vector<std::string>> Segments(std::string_view path) {
  std::optional<std::vector<base::FilePath>> segments =
      ParseWorkspaceFilePath(path);
  if (!segments) {
    return std::nullopt;
  }
  std::vector<std::string> names;
  for (const base::FilePath& segment : *segments) {
    names.push_back(segment.AsUTF8Unsafe());
  }
  return names;
}

std::string Bytes(const scoped_refptr<base::RefCountedMemory>& bytes) {
  return std::string(bytes->begin(), bytes->end());
}

}  // namespace

class LeoWorkspaceOpfsReaderTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.CreateUniqueTempDir());
    // In a default BrowserTaskEnvironment the IO thread is the main thread, so
    // the reader's IO work and AsyncFileTestHelper's run loops both work here.
    quota_manager_ = base::MakeRefCounted<storage::MockQuotaManager>(
        /*is_incognito=*/false, dir_.GetPath(),
        content::GetIOThreadTaskRunner({}),
        base::MakeRefCounted<storage::MockSpecialStoragePolicy>());
    quota_manager_proxy_ = base::MakeRefCounted<storage::MockQuotaManagerProxy>(
        quota_manager_.get(), content::GetIOThreadTaskRunner({}));
    context_ = CreateContext(/*off_the_record=*/false);
  }

  // A context like a profile's, which allows chrome-untrusted file systems.
  // ReadOpfsFile() reads from any context, so the test makes its own, in
  // either profile mode, rather than a TestingProfile's, which would allow
  // them only under a content client installed before the profile is made.
  scoped_refptr<storage::FileSystemContext> CreateContext(bool off_the_record) {
    return storage::FileSystemContext::Create(
        content::GetIOThreadTaskRunner({}),
        base::ThreadPool::CreateSequencedTaskRunner({base::MayBlock()}),
        storage::ExternalMountPoints::CreateRefCounted(),
        base::MakeRefCounted<storage::MockSpecialStoragePolicy>(),
        quota_manager_proxy_,
        std::vector<std::unique_ptr<storage::FileSystemBackend>>(),
        std::vector<storage::URLRequestAutoMountHandler>(), dir_.GetPath(),
        storage::FileSystemOptions(
            off_the_record ? storage::FileSystemOptions::PROFILE_MODE_INCOGNITO
                           : storage::FileSystemOptions::PROFILE_MODE_NORMAL,
            /*force_in_memory=*/off_the_record,
            {content::kChromeUIUntrustedScheme}));
  }

  // Opens the OPFS of |storage_key| in |context|, with |mode|, and returns its
  // root, or an error.
  static base::expected<storage::FileSystemURL, base::File::Error>
  OpenFileSystem(storage::FileSystemContext* context,
                 const blink::StorageKey& storage_key,
                 storage::OpenFileSystemMode mode) {
    base::test::TestFuture<storage::FileSystemURL, std::string,
                           base::File::Error>
        opened;
    context->OpenFileSystem(
        storage_key, /*bucket=*/std::nullopt, storage::kFileSystemTypeTemporary,
        mode,
        opened.GetCallback<const storage::FileSystemURL&, const std::string&,
                           base::File::Error>());
    if (opened.Get<2>() != base::File::FILE_OK) {
      return base::unexpected(opened.Get<2>());
    }
    return opened.Get<0>();
  }

  // The OPFS root of |storage_key| in |context|, created if need be.
  static storage::FileSystemURL Root(storage::FileSystemContext* context,
                                     const blink::StorageKey& storage_key) {
    auto root = OpenFileSystem(context, storage_key,
                               storage::OPEN_FILE_SYSTEM_CREATE_IF_NONEXISTENT);
    CHECK(root.has_value());
    return *root;
  }

  // |root|'s descendant at |path|, made of ASCII segments.
  static storage::FileSystemURL Child(storage::FileSystemContext* context,
                                      const storage::FileSystemURL& root,
                                      std::string_view path) {
    storage::FileSystemURL url = context->CreateCrackedFileSystemURL(
        root.storage_key(), root.mount_type(),
        root.virtual_path().AppendASCII(path));
    if (root.bucket()) {
      url.SetBucket(*root.bucket());
    }
    return url;
  }

  // Writes |data| to |path| in the OPFS of |storage_key|.
  void WriteFile(const blink::StorageKey& storage_key,
                 std::string_view path,
                 std::string_view data) {
    WriteFileTo(context_.get(), storage_key, path, data);
  }

  // Writes |data| to |path| in the OPFS of |storage_key| in |context|.
  static void WriteFileTo(storage::FileSystemContext* context,
                          const blink::StorageKey& storage_key,
                          std::string_view path,
                          std::string_view data) {
    const storage::FileSystemURL root = Root(context, storage_key);
    ASSERT_EQ(base::File::FILE_OK,
              AsyncFileTestHelper::CreateFileWithData(
                  context, Child(context, root, path), data));
  }

  void CreateDirectory(const blink::StorageKey& storage_key,
                       std::string_view path) {
    const storage::FileSystemURL root = Root(context_.get(), storage_key);
    ASSERT_EQ(base::File::FILE_OK,
              AsyncFileTestHelper::CreateDirectory(
                  context_.get(), Child(context_.get(), root, path)));
  }

  WorkspaceFileReadResult Read(const blink::StorageKey& storage_key,
                               std::string_view path,
                               int64_t max_size = kMaxSize) {
    base::test::TestFuture<WorkspaceFileReadResult> read;
    ReadOpfsFile(
        WorkspaceOpfsFile(context_, storage_key, *ParseWorkspaceFilePath(path)),
        max_size, read.GetCallback());
    return read.Take();
  }

  base::expected<WorkspaceOpfsFile, WorkspaceFileReadError> Resolve(
      std::string_view workspace_id,
      std::string_view path) {
    return ResolveWorkspaceOpfsFile(&profile_, workspace_id, path);
  }

  content::BrowserTaskEnvironment task_environment_;
  TestingProfile profile_;
  base::ScopedTempDir dir_;
  scoped_refptr<storage::MockQuotaManager> quota_manager_;
  scoped_refptr<storage::MockQuotaManagerProxy> quota_manager_proxy_;
  scoped_refptr<storage::FileSystemContext> context_;
};

// The rules are the workspace page's (splitPath() in file_ops.ts), so a path
// the page's tools wrote a file at reads that file.
TEST_F(LeoWorkspaceOpfsReaderTest, ParsesPathsAsThePageDoes) {
  EXPECT_THAT(Segments("a.txt"), Optional(ElementsAre("a.txt")));
  EXPECT_THAT(Segments("docs/sub/my page.html"),
              Optional(ElementsAre("docs", "sub", "my page.html")));
  EXPECT_THAT(Segments("./a//b/."), Optional(ElementsAre("a", "b")));
  EXPECT_THAT(Segments(" a / b.txt "), Optional(ElementsAre("a", "b.txt")));
  EXPECT_THAT(Segments(".hidden/..b"), Optional(ElementsAre(".hidden", "..b")));
  // File System Access allows noncharacters, here U+FFFE, in names.
  EXPECT_THAT(Segments("\xEF\xBF\xBE.txt"),
              Optional(ElementsAre("\xEF\xBF\xBE.txt")));

  EXPECT_FALSE(Segments(".."));
  EXPECT_FALSE(Segments(" .. "));
  EXPECT_FALSE(Segments("a/../b"));
  EXPECT_FALSE(Segments("a\\b"));
  EXPECT_FALSE(Segments(std::string_view("a\0b", 3)));
  EXPECT_FALSE(Segments("\xff.txt"));
  EXPECT_FALSE(Segments(""));
  EXPECT_FALSE(Segments("/"));
  EXPECT_FALSE(Segments("./."));
  EXPECT_FALSE(Segments(" / \t/ "));

  // Only ASCII whitespace is trimmed. The page trims other whitespace too, so
  // it can't have written a file whose name starts or ends with any.
  EXPECT_THAT(Segments("\u00a0a.txt"), Optional(ElementsAre("\u00a0a.txt")));
}

TEST_F(LeoWorkspaceOpfsReaderTest, ReadsAFile) {
  const blink::StorageKey key = WorkspaceStorageKey(NewWorkspaceId());
  WriteFile(key, "a.txt", "hello");
  WorkspaceFileReadResult result = Read(key, "a.txt");
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ("hello", Bytes(*result));
}

TEST_F(LeoWorkspaceOpfsReaderTest, ReadsAnEmptyFile) {
  const blink::StorageKey key = WorkspaceStorageKey(NewWorkspaceId());
  WriteFile(key, "empty.txt", "");
  WorkspaceFileReadResult result = Read(key, "empty.txt");
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ("", Bytes(*result));
}

TEST_F(LeoWorkspaceOpfsReaderTest, ReadsANestedFile) {
  const blink::StorageKey key = WorkspaceStorageKey(NewWorkspaceId());
  CreateDirectory(key, "docs");
  CreateDirectory(key, "docs/sub");
  WriteFile(key, "docs/sub/b.css", "p {}");
  WriteFile(key, "b.css", "root");
  WorkspaceFileReadResult result = Read(key, "./docs//sub/b.css");
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ("p {}", Bytes(*result));
}

TEST_F(LeoWorkspaceOpfsReaderTest, FailsForAMissingFile) {
  const blink::StorageKey key = WorkspaceStorageKey(NewWorkspaceId());
  WriteFile(key, "a.txt", "hello");
  EXPECT_EQ(base::unexpected(WorkspaceFileReadError::kNotFound),
            Read(key, "b.txt"));
  EXPECT_EQ(base::unexpected(WorkspaceFileReadError::kNotFound),
            Read(key, "a.txt/b.txt"));
}

TEST_F(LeoWorkspaceOpfsReaderTest, FailsForADirectory) {
  const blink::StorageKey key = WorkspaceStorageKey(NewWorkspaceId());
  CreateDirectory(key, "docs");
  EXPECT_EQ(base::unexpected(WorkspaceFileReadError::kNotAFile),
            Read(key, "docs"));
}

TEST_F(LeoWorkspaceOpfsReaderTest, FailsForAFileOverTheLimit) {
  const blink::StorageKey key = WorkspaceStorageKey(NewWorkspaceId());
  WriteFile(key, "a.txt", "hello");
  EXPECT_TRUE(Read(key, "a.txt", /*max_size=*/5).has_value());
  EXPECT_EQ(base::unexpected(WorkspaceFileReadError::kTooLarge),
            Read(key, "a.txt", /*max_size=*/4));
}

// A read never creates a file system for a workspace that has none.
TEST_F(LeoWorkspaceOpfsReaderTest, FailsForAnOriginWithNoFileSystem) {
  const blink::StorageKey key = WorkspaceStorageKey(NewWorkspaceId());
  EXPECT_EQ(base::unexpected(WorkspaceFileReadError::kNotFound),
            Read(key, "a.txt"));
  EXPECT_EQ(base::unexpected(base::File::FILE_ERROR_NOT_FOUND),
            OpenFileSystem(context_.get(), key,
                           storage::OPEN_FILE_SYSTEM_FAIL_IF_NONEXISTENT));
}

// An off-the-record OPFS is in memory, with no file on disk to read.
TEST_F(LeoWorkspaceOpfsReaderTest, FailsOffTheRecord) {
  scoped_refptr<storage::FileSystemContext> context =
      CreateContext(/*off_the_record=*/true);
  const blink::StorageKey key = WorkspaceStorageKey(NewWorkspaceId());
  WriteFileTo(context.get(), key, "a.txt", "hello");
  base::test::TestFuture<WorkspaceFileReadResult> read;
  ReadOpfsFile(
      WorkspaceOpfsFile(context, key, *ParseWorkspaceFilePath("a.txt")),
      kMaxSize, read.GetCallback());
  // Even a read that fails without looking at storage replies later.
  EXPECT_FALSE(read.IsReady());
  EXPECT_EQ(base::unexpected(WorkspaceFileReadError::kInMemory), read.Take());
}

// The storage is the workspace page's own, found from the ID alone.
TEST_F(LeoWorkspaceOpfsReaderTest, ResolvesAFileInTheWorkspacesOwnStorage) {
  const std::string id = NewWorkspaceId();
  auto file = Resolve(id, "./docs//a.txt");
  ASSERT_TRUE(file.has_value());
  EXPECT_EQ(WorkspaceStorageKey(id), file->storage_key);
  EXPECT_EQ(profile_.GetDefaultStoragePartition()->GetFileSystemContext(),
            file->context.get());
  EXPECT_THAT(file->segments, ElementsAre(base::FilePath::FromASCII("docs"),
                                          base::FilePath::FromASCII("a.txt")));
}

TEST_F(LeoWorkspaceOpfsReaderTest, FailsForAnInvalidWorkspaceOrPath) {
  EXPECT_EQ(WorkspaceFileReadError::kInvalidWorkspace,
            Resolve("abc", "a.txt").error());
  EXPECT_EQ(WorkspaceFileReadError::kInvalidWorkspace,
            Resolve(base::ToUpperASCII(NewWorkspaceId()), "a.txt").error());
  EXPECT_EQ(WorkspaceFileReadError::kInvalidPath,
            Resolve(NewWorkspaceId(), "a/../b.txt").error());
  EXPECT_EQ(WorkspaceFileReadError::kInvalidPath,
            Resolve(NewWorkspaceId(), "").error());
}

// A workspace with a folder the user picked keeps its files there, so whatever
// its OPFS holds isn't shown as its files.
TEST_F(LeoWorkspaceOpfsReaderTest, FailsForAWorkspaceWithAFolder) {
  ChromePermissionsClient::GetInstance();
  const std::string id = NewWorkspaceId();
  const GURL page_url = WorkspacePageUrl(id);
  HostContentSettingsMapFactory::GetForProfile(&profile_)
      ->SetContentSettingDefaultScope(
          page_url, page_url, ContentSettingsType::FILE_SYSTEM_READ_GUARD,
          CONTENT_SETTING_ALLOW);
  EXPECT_EQ(WorkspaceFileReadError::kFolderBacked,
            Resolve(id, "a.txt").error());
}

}  // namespace ai_chat

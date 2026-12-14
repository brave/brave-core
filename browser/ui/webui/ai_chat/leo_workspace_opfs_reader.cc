// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/leo_workspace_opfs_reader.h"

#include <string>
#include <utility>

#include "base/check.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/uuid.h"
#include "brave/components/ai_chat/content/browser/workspace_associated_content.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/storage_partition.h"
#include "storage/browser/blob/scoped_file.h"
#include "storage/browser/file_system/file_system_context.h"
#include "storage/browser/file_system/file_system_operation_runner.h"
#include "storage/browser/file_system/file_system_url.h"
#include "storage/browser/file_system/open_file_system_mode.h"
#include "storage/common/file_system/file_system_types.h"
#include "storage/common/file_system/file_system_util.h"
#include "third_party/blink/public/common/storage_key/storage_key.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ai_chat {

namespace {

// What is left to do for a read once its file system is open.
struct OpfsFileRead {
  std::vector<base::FilePath> segments;
  int64_t max_size;
  ReadWorkspaceFileCallback callback;
};

void Fail(ReadWorkspaceFileCallback callback, WorkspaceFileReadError error) {
  std::move(callback).Run(base::unexpected(error));
}

// Reads all of the file at |path|, which was |size| bytes when it was found.
WorkspaceFileReadResult ReadWholeFile(const base::FilePath& path,
                                      int64_t size) {
  std::string contents;
  if (!base::ReadFileToStringWithMaxSize(path, &contents,
                                         base::checked_cast<size_t>(size)) ||
      contents.size() != base::checked_cast<size_t>(size)) {
    return base::unexpected(WorkspaceFileReadError::kReadFailed);
  }
  return base::MakeRefCounted<base::RefCountedString>(std::move(contents));
}

void DidCreateSnapshot(scoped_refptr<storage::FileSystemContext> context,
                       OpfsFileRead read,
                       base::File::Error error,
                       const base::File::Info& info,
                       const base::FilePath& platform_path,
                       storage::ScopedFile temp_file) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  // OPFS snapshots are the file itself, so there is no copy to keep alive.
  CHECK(temp_file.path().empty());
  if (error == base::File::FILE_ERROR_NOT_A_FILE || info.is_directory) {
    Fail(std::move(read.callback), WorkspaceFileReadError::kNotAFile);
    return;
  }
  if (error != base::File::FILE_OK) {
    Fail(std::move(read.callback), WorkspaceFileReadError::kNotFound);
    return;
  }
  if (info.size > read.max_size) {
    Fail(std::move(read.callback), WorkspaceFileReadError::kTooLarge);
    return;
  }
  // |read.callback| posts back to the sequence that asked for the file.
  context->default_file_task_runner()->PostTask(
      FROM_HERE, base::BindOnce(&ReadWholeFile, platform_path, info.size)
                     .Then(std::move(read.callback)));
}

void DidOpenFileSystem(scoped_refptr<storage::FileSystemContext> context,
                       OpfsFileRead read,
                       const storage::FileSystemURL& root,
                       const std::string& name,
                       base::File::Error error) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  if (error != base::File::FILE_OK) {
    Fail(std::move(read.callback), WorkspaceFileReadError::kNotFound);
    return;
  }
  // Built as FileSystemAccessDirectoryHandleImpl builds a child's URL.
  base::FilePath path = root.virtual_path();
  for (const base::FilePath& segment : read.segments) {
    path = path.Append(segment);
  }
  storage::FileSystemURL url = context->CreateCrackedFileSystemURL(
      root.storage_key(), root.mount_type(), path);
  // Without the root's bucket, the file would be looked up in the default
  // bucket.
  if (root.bucket()) {
    url.SetBucket(*root.bucket());
  }
  if (!url.is_valid()) {
    Fail(std::move(read.callback), WorkspaceFileReadError::kNotFound);
    return;
  }
  storage::FileSystemOperationRunner* runner = context->operation_runner();
  runner->CreateSnapshotFile(
      url,
      base::BindOnce(&DidCreateSnapshot, std::move(context), std::move(read)));
}

void OpenFileSystemOnIOThread(scoped_refptr<storage::FileSystemContext> context,
                              const blink::StorageKey& storage_key,
                              OpfsFileRead read) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::IO);
  storage::FileSystemContext* context_ptr = context.get();
  // Never creates the file system of a workspace that has none.
  context_ptr->OpenFileSystem(
      storage_key, /*bucket=*/std::nullopt, storage::kFileSystemTypeTemporary,
      storage::OPEN_FILE_SYSTEM_FAIL_IF_NONEXISTENT,
      base::BindOnce(&DidOpenFileSystem, std::move(context), std::move(read)));
}

}  // namespace

WorkspaceOpfsFile::WorkspaceOpfsFile(
    scoped_refptr<storage::FileSystemContext> context,
    blink::StorageKey storage_key,
    std::vector<base::FilePath> segments)
    : context(std::move(context)),
      storage_key(std::move(storage_key)),
      segments(std::move(segments)) {}
WorkspaceOpfsFile::WorkspaceOpfsFile(WorkspaceOpfsFile&&) = default;
WorkspaceOpfsFile& WorkspaceOpfsFile::operator=(WorkspaceOpfsFile&&) = default;
WorkspaceOpfsFile::~WorkspaceOpfsFile() = default;

std::optional<std::vector<base::FilePath>> ParseWorkspaceFilePath(
    std::string_view path) {
  // File System Access allows noncharacters in names.
  if (!base::IsStringUTF8AllowingNoncharacters(path)) {
    return std::nullopt;
  }
  std::vector<base::FilePath> segments;
  for (std::string_view segment : base::SplitStringPiece(
           path, "/", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (segment == ".") {
      continue;
    }
    // base::FilePath ends at a NUL, so a name with one would name another
    // entry.
    if (segment == ".." || segment.find('\\') != std::string_view::npos ||
        segment.find('\0') != std::string_view::npos) {
      return std::nullopt;
    }
    segments.push_back(storage::StringToFilePath(std::string(segment)));
  }
  if (segments.empty()) {
    return std::nullopt;
  }
  return segments;
}

base::expected<WorkspaceOpfsFile, WorkspaceFileReadError>
ResolveWorkspaceOpfsFile(content::BrowserContext* browser_context,
                         std::string_view workspace_id,
                         std::string_view path) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  const base::Uuid uuid = base::Uuid::ParseLowercase(workspace_id);
  if (!uuid.is_valid()) {
    return base::unexpected(WorkspaceFileReadError::kInvalidWorkspace);
  }
  std::optional<std::vector<base::FilePath>> segments =
      ParseWorkspaceFilePath(path);
  if (!segments) {
    return base::unexpected(WorkspaceFileReadError::kInvalidPath);
  }

  // The workspace's files are in the storage of its own page's origin.
  const GURL page_url =
      WorkspaceAssociatedContent::BuildPageUrl(uuid.AsLowercaseString());
  const url::Origin page_origin = url::Origin::Create(page_url);
  // A workspace with a folder keeps its files there, not in its OPFS, which
  // holds nothing, or files left from before it had a folder.
  if (WorkspaceAssociatedContent::HasFolderAccess(browser_context,
                                                  page_origin)) {
    return base::unexpected(WorkspaceFileReadError::kFolderBacked);
  }
  return WorkspaceOpfsFile(
      base::WrapRefCounted(browser_context->GetStoragePartitionForUrl(page_url)
                               ->GetFileSystemContext()),
      blink::StorageKey::CreateFirstParty(page_origin), std::move(*segments));
}

void ReadOpfsFile(WorkspaceOpfsFile file,
                  int64_t max_size,
                  ReadWorkspaceFileCallback callback) {
  callback = base::BindPostTaskToCurrentDefault(std::move(callback));
  // An off-the-record OPFS is held in memory, so it has no file to read.
  if (file.context->is_incognito()) {
    Fail(std::move(callback), WorkspaceFileReadError::kInMemory);
    return;
  }
  content::GetIOThreadTaskRunner({})->PostTask(
      FROM_HERE,
      base::BindOnce(&OpenFileSystemOnIOThread, std::move(file.context),
                     std::move(file.storage_key),
                     OpfsFileRead{std::move(file.segments), max_size,
                                  std::move(callback)}));
}

}  // namespace ai_chat

// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_WEBUI_AI_CHAT_LEO_WORKSPACE_OPFS_READER_H_
#define BRAVE_BROWSER_UI_WEBUI_AI_CHAT_LEO_WORKSPACE_OPFS_READER_H_

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/scoped_refptr.h"
#include "base/types/expected.h"
#include "third_party/blink/public/common/storage_key/storage_key.h"

namespace content {
class BrowserContext;
}  // namespace content

namespace storage {
class FileSystemContext;
}  // namespace storage

namespace ai_chat {

// Why a workspace file couldn't be read.
enum class WorkspaceFileReadError {
  // The workspace ID isn't a lowercase UUID.
  kInvalidWorkspace,
  // The path isn't one the workspace page could have given a file.
  kInvalidPath,
  // The workspace's folder is one the user picked, which the browser doesn't
  // read from, rather than its origin private file system (OPFS).
  kFolderBacked,
  // The OPFS is held in memory, as it is off the record, so there is no file
  // on disk to read.
  kInMemory,
  // There is no such file, or no OPFS at all.
  kNotFound,
  // The path names a directory.
  kNotAFile,
  // The file is larger than the caller allows.
  kTooLarge,
  // The file changed or couldn't be read while it was being read.
  kReadFailed,
};

// The whole file, or why it couldn't be read.
using WorkspaceFileReadResult =
    base::expected<scoped_refptr<base::RefCountedMemory>,
                   WorkspaceFileReadError>;
using ReadWorkspaceFileCallback =
    base::OnceCallback<void(WorkspaceFileReadResult)>;

// Splits |path|, a file's path relative to its workspace's root, into the
// names of its segments, by the rules the workspace page's file tools follow:
// split on '/', trim each segment, and skip empty and "." segments. Fails for
// "..", a '\' or NUL in a segment, non-UTF-8 input, and a path with no
// segments. Trimming covers ASCII whitespace only, so a segment the page would
// trim of other whitespace names a file the page can't have written.
std::optional<std::vector<base::FilePath>> ParseWorkspaceFilePath(
    std::string_view path);

// A file in an origin private file system (OPFS): where to read it from.
struct WorkspaceOpfsFile {
  WorkspaceOpfsFile(scoped_refptr<storage::FileSystemContext> context,
                    blink::StorageKey storage_key,
                    std::vector<base::FilePath> segments);
  WorkspaceOpfsFile(WorkspaceOpfsFile&&);
  WorkspaceOpfsFile& operator=(WorkspaceOpfsFile&&);
  ~WorkspaceOpfsFile();

  scoped_refptr<storage::FileSystemContext> context;
  // The OPFS's owner.
  blink::StorageKey storage_key;
  // The file's path from the root of the OPFS.
  std::vector<base::FilePath> segments;
};

// Finds the file at |path| in the OPFS of the workspace |workspace_id|, the
// UUID in its chrome-untrusted://<uuid>.leo-workspace origin. Fails for an
// invalid ID or path, and for a workspace with a user-picked folder, which
// keeps its files there. Call on the UI thread.
base::expected<WorkspaceOpfsFile, WorkspaceFileReadError>
ResolveWorkspaceOpfsFile(content::BrowserContext* browser_context,
                         std::string_view workspace_id,
                         std::string_view path);

// Reads all of |file|, failing for one over |max_size| bytes. |callback|
// always runs later, on the calling sequence.
void ReadOpfsFile(WorkspaceOpfsFile file,
                  int64_t max_size,
                  ReadWorkspaceFileCallback callback);

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_UI_WEBUI_AI_CHAT_LEO_WORKSPACE_OPFS_READER_H_

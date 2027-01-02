/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/core/browser/content_hash_list.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/feature_list.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "url/gurl.h"

namespace brave_shields {

namespace {

constexpr char kListFileName[] = "content_hash_list.txt";

std::optional<std::string> ReadFile(const base::FilePath& path) {
  std::string contents;
  if (!base::ReadFileToString(path, &contents)) {
    return std::nullopt;
  }
  return contents;
}

// Strict, so a line can only name a plain host: no port, credentials or
// anything GURL would rewrite.
bool IsValidCanonicalHost(std::string_view host) {
  if (std::ranges::any_of(host, [](char c) {
        return c == ':' || c == '@' || base::IsAsciiWhitespace(c);
      })) {
    return false;
  }
  const GURL url(base::StrCat({"https://", host, "/"}));
  return url.is_valid() && url.host() == host;
}

// `canonical` is "/path" or "host/path".
bool ParseCanonical(std::string_view canonical, ContentHashList::Entry& entry) {
  const size_t slash = canonical.find('/');
  if (slash == std::string_view::npos) {
    return false;
  }
  const std::string_view host = canonical.substr(0, slash);
  if (!host.empty() && !IsValidCanonicalHost(host)) {
    return false;
  }
  entry.canonical_host = std::string(host);
  entry.canonical_path = std::string(canonical.substr(slash));
  return true;
}

}  // namespace

// static
ContentHashList* ContentHashList::GetInstance() {
  static base::NoDestructor<ContentHashList> instance;
  return instance.get();
}

ContentHashList::ContentHashList() {
  const auto* command_line = base::CommandLine::ForCurrentProcess();
  if (base::FeatureList::IsEnabled(
          features::kBraveAdblockContentHashBlocking) &&
      command_line->HasSwitch(kContentHashListSwitch)) {
    LoadFromFile(command_line->GetSwitchValuePath(kContentHashListSwitch));
  }
}

ContentHashList::~ContentHashList() = default;

void ContentHashList::Load(std::string_view contents) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Even a renderer still waiting for the update must stop relying on old
  // negatives before we change the list. Never reuse a published region.
  if (size_filter_) {
    size_filter_->WritableRef().Invalidate();
    size_filter_.reset();
  }
  entries_.clear();
  max_size_ = 0;
  for (std::string_view line : base::SplitStringPiece(
           contents, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (line.starts_with('#')) {
      continue;
    }
    std::vector<std::string_view> fields = base::SplitStringPiece(
        line, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
    Hash hash;
    Entry entry;
    if (fields.size() != 3 || !base::HexStringToSpan(fields[0], hash) ||
        !base::StringToUint64(fields[1], &entry.size) || entry.size == 0 ||
        !ParseCanonical(fields[2], entry)) {
      continue;
    }
    entries_.insert_or_assign(hash, std::move(entry));
  }
  // Derive both values from the final entries (last valid duplicate wins).
  if (!entries_.empty()) {
    size_filter_ = ContentHashSizeFilter::Memory::Create();
    for (const auto& [hash, entry] : entries_) {
      max_size_ = std::max(max_size_, entry.size);
      if (size_filter_) {
        size_filter_->WritableRef().Add(entry.size);
      }
    }
    if (size_filter_) {
      size_filter_->WritableRef().Publish();
    }
  }
  VLOG(1) << "Content hash list loaded: " << entries_.size()
          << " entries, max size " << max_size_;
  observers_.Notify(&Observer::OnContentHashListUpdated);
}

void ContentHashList::LoadFromFile(const base::FilePath& path) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadFile, path),
      base::BindOnce(
          [](ContentHashList* list, base::FilePath path,
             std::optional<std::string> contents) {
            if (!contents) {
              LOG(ERROR) << "Failed to read content hash list: " << path;
              return;
            }
            list->Load(*contents);
          },
          // Never destroyed.
          base::Unretained(this), path));
}

void ContentHashList::OnComponentReady(const base::FilePath& install_dir) {
  LoadFromFile(install_dir.AppendASCII(kListFileName));
}

const ContentHashList::Entry* ContentHashList::Find(
    base::span<const uint8_t> sha256) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (sha256.size() != crypto::hash::kSha256Size) {
    return nullptr;
  }
  Hash key;
  base::span(key).copy_from(sha256);
  auto it = entries_.find(key);
  return it == entries_.end() ? nullptr : &it->second;
}

uint64_t ContentHashList::max_size() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return max_size_;
}

bool ContentHashList::MayMatchSize(uint64_t size) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return !size_filter_ || size_filter_->ReadOnlyRef().MayMatch(size);
}

base::ReadOnlySharedMemoryRegion ContentHashList::DuplicateSizeFilter() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return size_filter_ ? size_filter_->DuplicateReadOnlyRegion()
                      : base::ReadOnlySharedMemoryRegion();
}

void ContentHashList::AddObserver(Observer* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.AddObserver(observer);
}

void ContentHashList::RemoveObserver(Observer* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.RemoveObserver(observer);
}

}  // namespace brave_shields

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

constexpr char kPrefixBodiesSwitch[] = "brave-content-hash-prefix-bodies";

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

struct ListFile {
  std::string contents;
  std::vector<uint32_t> prefixes;
};

// Verify the complete decoded fixtures off the UI thread. The directory is
// supplied explicitly for local measurements, never by a component or page.
std::vector<uint32_t> VerifyPrefixes(std::string_view contents,
                                     const base::FilePath& directory) {
  std::vector<uint32_t> keys;
  size_t remaining = 32 * 1024 * 1024;
  for (std::string_view line : base::SplitStringPiece(
           contents, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (line.starts_with('#')) {
      continue;
    }
    auto fields = base::SplitStringPiece(line, ",", base::TRIM_WHITESPACE,
                                         base::SPLIT_WANT_ALL);
    ContentHashList::Hash hash;
    size_t size = 0;
    if (fields.size() != 3 || !base::HexStringToSpan(fields[0], hash) ||
        !base::StringToSizeT(fields[1], &size) || !size || size > remaining ||
        size > 1024 * 1024 || keys.size() >= 4096) {
      return {};
    }
    const auto path = directory.AppendASCII(base::HexEncodeLower(hash));
    std::string body;
    if (!base::ReadFileToStringWithMaxSize(path, &body, size) ||
        body.size() != size || crypto::hash::Sha256(body) != hash) {
      return {};
    }
    remaining -= size;
    keys.push_back(ContentHashSizeFilter::PrefixKey(body));
  }
  return keys;
}

std::optional<ListFile> ReadFile(const base::FilePath& path,
                                 const base::FilePath& directory) {
  ListFile file;
  if (!base::ReadFileToString(path, &file.contents)) {
    return std::nullopt;
  }
  if (!directory.empty()) {
    file.prefixes = VerifyPrefixes(file.contents, directory);
  }
  return file;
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
    LoadFromFile(command_line->GetSwitchValuePath(kContentHashListSwitch),
                 command_line->GetSwitchValuePath(kPrefixBodiesSwitch));
  }
}

ContentHashList::~ContentHashList() = default;

void ContentHashList::Load(std::string_view contents) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  ++load_generation_;
  LoadInternal(contents, {});
}

void ContentHashList::LoadInternal(
    std::string_view contents,
    base::span<const uint32_t> verified_prefixes) {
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
      // A rejected row or duplicate digest disables the entire shortcut.
      if (verified_prefixes.size() == entries_.size()) {
        size_filter_->WritableRef().AddVerifiedPrefixes(verified_prefixes);
        VLOG(1) << "CARB: verified prefixes " << verified_prefixes.size();
      }
      size_filter_->WritableRef().Publish();
    }
  }
  VLOG(1) << "Content hash list loaded: " << entries_.size()
          << " entries, max size " << max_size_;
  observers_.Notify(&Observer::OnContentHashListUpdated);
}

void ContentHashList::LoadFromFile(const base::FilePath& path,
                                   const base::FilePath& prefix_bodies) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const uint64_t generation = ++load_generation_;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadFile, path, prefix_bodies),
      base::BindOnce(
          [](ContentHashList* list, uint64_t generation, base::FilePath path,
             std::optional<ListFile> file) {
            if (generation != list->load_generation_) {
              return;
            }
            if (!file) {
              LOG(ERROR) << "Failed to read content hash list: " << path;
              return;
            }
            list->LoadInternal(file->contents, file->prefixes);
          },
          // Never destroyed.
          base::Unretained(this), generation, path));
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

/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_BROWSER_CONTENT_HASH_LIST_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_BROWSER_CONTENT_HASH_LIST_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "base/no_destructor.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/sequence_checker.h"
#include "brave/components/brave_shields/core/common/content_hash_size_filter.h"
#include "crypto/hash.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_map.h"

namespace brave_shields {

// Loads the list from a local file instead of the component. Used until the
// list ships via component updater.
inline constexpr char kContentHashListSwitch[] = "brave-content-hash-list";

// The content-aware resource blocking (CARB) list: SHA-256 of a resource body
// -> the canonical URL to check it against in the adblock engine.
// Format, one entry per line: "<sha256 hex>,<size in bytes>,<canonical>".
// A canonical starting with '/' is a path: the copy's URL with that path. One
// like "www.google-analytics.com/analytics.js" is a host and path: the copy's
// URL with that host, no port, and that path, so host-anchored rules (e.g. a
// $redirect to a stub) apply to copies on other hosts.
// Must be used on the UI thread.
class ContentHashList {
 public:
  using Hash = std::array<uint8_t, crypto::hash::kSha256Size>;

  struct Entry {
    uint64_t size = 0;
    // Empty for a path-only entry.
    std::string canonical_host;
    std::string canonical_path;
  };

  class Observer : public base::CheckedObserver {
   public:
    virtual void OnContentHashListUpdated() = 0;
  };

  static ContentHashList* GetInstance();

  ContentHashList(const ContentHashList&) = delete;
  ContentHashList& operator=(const ContentHashList&) = delete;

  // Replaces the list with the parsed `contents`. Malformed lines are skipped.
  void Load(std::string_view contents);
  // Local experiment only: an optional directory of decoded bodies named by
  // digest. Missing or unverifiable bodies disable early release for the list.
  void LoadFromFile(const base::FilePath& path,
                    const base::FilePath& prefix_bodies = {});
  // Installed-component entry point.
  void OnComponentReady(const base::FilePath& install_dir);

  const Entry* Find(base::span<const uint8_t> sha256) const;
  // Largest listed body size; 0 when the list is empty. Bodies larger than
  // this can never match, so renderers stop holding them past this size.
  uint64_t max_size() const;

  // Optional acceleration for worker and renderer checks, respectively.
  bool MayMatchSize(uint64_t size) const;
  base::ReadOnlySharedMemoryRegion DuplicateSizeFilter() const;

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

 private:
  friend base::NoDestructor<ContentHashList>;

  ContentHashList();
  ~ContentHashList();

  void LoadInternal(std::string_view contents,
                    base::span<const uint32_t> verified_prefixes);

  uint64_t load_generation_ = 0;
  absl::flat_hash_map<Hash, Entry> entries_;
  uint64_t max_size_ = 0;
  std::optional<ContentHashSizeFilter::Memory> size_filter_;
  base::ObserverList<Observer> observers_;

  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_BROWSER_CONTENT_HASH_LIST_H_

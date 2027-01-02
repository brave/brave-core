/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_COMMON_CONTENT_HASH_SIZE_FILTER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_COMMON_CONTENT_HASH_SIZE_FILTER_H_

#include <array>
#include <atomic>
#include <cstdint>
#include <string_view>

#include "base/containers/span.h"
#include "base/hash/hash.h"
#include "base/memory/structured_shared_memory.h"

namespace brave_shields {

// One region per list, shared read-only with all renderers. The browser
// fills the bitmap before publishing it and never mutates the bits afterwards.
// Only the validity flag changes while readers can see the region.
class ContentHashSizeFilter {
 public:
  using Memory = base::StructuredSharedMemory<ContentHashSizeFilter>;
  static constexpr uint64_t kSizeLimit = (64 * 1024 - 1) * 8;
  static constexpr size_t kPrefixSize = 64;

  void Add(uint64_t size) {
    if (size < kSizeLimit) {
      bits_[size / 8] |= 1u << (size % 8);
    }
  }

  void Publish() { active_.store(true); }
  void Invalidate() { active_.store(false); }

  // Both processes need the same bucket. Collisions simply retain the full
  // check. Never use this key for a blocking or replacement decision.
  static uint32_t PrefixKey(std::string_view body) {
    return base::PersistentHash(body.substr(0, kPrefixSize));
  }

  void AddVerifiedPrefixes(base::span<const uint32_t> keys) {
    for (uint32_t key : keys) {
      for (uint32_t bit : {key & 0xffffu, key >> 16}) {
        prefixes_[bit / 8] |= 1u << (bit % 8);
      }
    }
    has_prefixes_ = !keys.empty();
  }

  bool MayMatchPrefix(std::string_view body) const {
    if (!has_prefixes_ || body.size() < kPrefixSize) {
      return true;
    }
    const uint32_t key = PrefixKey(body);
    for (uint32_t bit : {key & 0xffffu, key >> 16}) {
      if (!(prefixes_[bit / 8] & (1u << (bit % 8)))) {
        return !active_.load();
      }
    }
    return true;
  }

  // A negative answer is conclusive only for a live, in-range snapshot.
  bool MayMatch(uint64_t size) const {
    return size >= kSizeLimit || !active_.load() ||
           (bits_[size / 8] & (1u << (size % 8)));
  }

 private:
  std::array<uint8_t, kSizeLimit / 8> bits_{};
  std::atomic<bool> active_{false};
  std::array<uint8_t, 8192> prefixes_{};
  bool has_prefixes_ = false;
};

static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(sizeof(ContentHashSizeFilter) == 72 * 1024 + 1);

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_COMMON_CONTENT_HASH_SIZE_FILTER_H_

/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_COMMON_CONTENT_HASH_SIZE_FILTER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_COMMON_CONTENT_HASH_SIZE_FILTER_H_

#include <array>
#include <atomic>
#include <cstdint>

#include "base/memory/structured_shared_memory.h"

namespace brave_shields {

// One 64 KiB region per list, shared read-only with all renderers. The browser
// fills the bitmap before publishing it and never mutates the bits afterwards.
// Only the validity flag changes while readers can see the region.
class ContentHashSizeFilter {
 public:
  using Memory = base::StructuredSharedMemory<ContentHashSizeFilter>;
  static constexpr uint64_t kSizeLimit = (64 * 1024 - 1) * 8;

  void Add(uint64_t size) {
    if (size < kSizeLimit) {
      bits_[size / 8] |= 1u << (size % 8);
    }
  }

  void Publish() { active_.store(true); }
  void Invalidate() { active_.store(false); }

  // A negative answer is conclusive only for a live, in-range snapshot.
  bool MayMatch(uint64_t size) const {
    return size >= kSizeLimit || !active_.load() ||
           (bits_[size / 8] & (1u << (size % 8)));
  }

 private:
  std::array<uint8_t, kSizeLimit / 8> bits_{};
  std::atomic<bool> active_{false};
};

static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(sizeof(ContentHashSizeFilter) == 64 * 1024);

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_COMMON_CONTENT_HASH_SIZE_FILTER_H_

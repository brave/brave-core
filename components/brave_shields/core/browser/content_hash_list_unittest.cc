/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/core/browser/content_hash_list.h"

#include <limits>
#include <string>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_shields/core/common/content_hash_size_filter.h"
#include "crypto/hash.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_shields {

namespace {

// SHA-256 of "a" and "b".
constexpr char kHashA[] =
    "ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb";
constexpr char kHashB[] =
    "3e23e8160039594a33894f6564e1b1348bbd7a0088d42c4acb73eeaed59c009d";

class CountingObserver : public ContentHashList::Observer {
 public:
  void OnContentHashListUpdated() override { ++count; }
  int count = 0;
};

class UpdateObserver : public ContentHashList::Observer {
 public:
  void OnContentHashListUpdated() override { updated.SetValue(); }
  base::test::TestFuture<void> updated;
};

}  // namespace

class ContentHashListTest : public testing::Test {
 protected:
  void TearDown() override { list()->Load(""); }
  ContentHashList* list() { return ContentHashList::GetInstance(); }
};

TEST_F(ContentHashListTest, ParsesEntriesAndMaxSize) {
  list()->Load(base::StrCat({"# comment\n", kHashA, ",1,/fp/a.js\n", kHashB,
                             ",4096,/fingerprint2.min.js\n"}));

  const auto* a = list()->Find(crypto::hash::Sha256("a"));
  ASSERT_TRUE(a);
  EXPECT_EQ(1u, a->size);
  EXPECT_EQ("/fp/a.js", a->canonical_path);

  const auto* b = list()->Find(crypto::hash::Sha256("b"));
  ASSERT_TRUE(b);
  EXPECT_EQ("/fingerprint2.min.js", b->canonical_path);

  EXPECT_EQ(4096u, list()->max_size());
  EXPECT_FALSE(list()->Find(crypto::hash::Sha256("c")));
}

TEST_F(ContentHashListTest, SizeFilterUsesFinalValidEntries) {
  list()->Load(base::StrCat({kHashA, ",100,/old.js\n", kHashA, ",7,/a.js\n",
                             kHashB, ",8,/b.js\n", kHashB, ",6,invalid\n"}));
  EXPECT_EQ(8u, list()->max_size());
  EXPECT_FALSE(list()->MayMatchSize(6));
  EXPECT_TRUE(list()->MayMatchSize(7));
  EXPECT_TRUE(list()->MayMatchSize(8));
  EXPECT_FALSE(list()->MayMatchSize(100));
}

TEST_F(ContentHashListTest, InvalidateRendererFilterEvenWhenMaxIsUnchanged) {
  list()->Load(base::StrCat({kHashA, ",1,/a.js\n", kHashB, ",8,/b.js\n"}));
  auto previous = ContentHashSizeFilter::Memory::MapReadOnlyRegion(
      list()->DuplicateSizeFilter());
  ASSERT_TRUE(previous);
  EXPECT_TRUE(previous->ReadOnlyRef().MayMatch(1));
  EXPECT_FALSE(previous->ReadOnlyRef().MayMatch(2));

  list()->Load(base::StrCat({kHashA, ",2,/a.js\n", kHashB, ",8,/b.js\n"}));
  // A renderer that hasn't processed the update yet must still hash size 2.
  EXPECT_TRUE(previous->ReadOnlyRef().MayMatch(2));
  EXPECT_TRUE(list()->MayMatchSize(2));
  EXPECT_FALSE(list()->MayMatchSize(1));
  auto current = ContentHashSizeFilter::Memory::MapReadOnlyRegion(
      list()->DuplicateSizeFilter());
  ASSERT_TRUE(current);
  EXPECT_FALSE(current->ReadOnlyRef().MayMatch(1));
  EXPECT_TRUE(current->ReadOnlyRef().MayMatch(2));

  list()->Load("");
  EXPECT_TRUE(current->ReadOnlyRef().MayMatch(1));
  EXPECT_FALSE(list()->DuplicateSizeFilter().IsValid());
  EXPECT_TRUE(list()->MayMatchSize(1));
}

TEST_F(ContentHashListTest, OutOfRangeSizesAlwaysFallBackToHashing) {
  constexpr uint64_t kLimit = ContentHashSizeFilter::kSizeLimit;
  constexpr uint64_t kHuge = std::numeric_limits<uint64_t>::max();
  list()->Load(
      base::StrCat({kHashA, ",", base::NumberToString(kLimit - 1), ",/a.js\n",
                    kHashB, ",", base::NumberToString(kHuge), ",/b.js\n"}));
  EXPECT_EQ(kHuge, list()->max_size());
  EXPECT_FALSE(list()->MayMatchSize(kLimit - 2));
  EXPECT_TRUE(list()->MayMatchSize(kLimit - 1));
  EXPECT_TRUE(list()->MayMatchSize(kLimit));
  EXPECT_TRUE(list()->MayMatchSize(kHuge));
}

TEST_F(ContentHashListTest, PrefixIndexRequiresAllVerifiedBodies) {
  base::test::TaskEnvironment tasks;
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const std::string body(80, '\0');
  const std::string miss(80, 'x');
  const auto hash = base::HexEncodeLower(crypto::hash::Sha256(body));
  const auto path = dir.GetPath().AppendASCII("list");
  const auto fixture = dir.GetPath().AppendASCII(hash);
  ASSERT_TRUE(base::WriteFile(
      path, base::StrCat({hash, ",80,/a.js\n", kHashB, ",1,/b.js\n"})));
  auto reload = [&]() {
    UpdateObserver observer;
    base::ScopedObservation<ContentHashList, ContentHashList::Observer>
        observation(&observer);
    observation.Observe(list());
    list()->LoadFromFile(path, dir.GetPath());
    EXPECT_TRUE(observer.updated.Wait());
    return ContentHashSizeFilter::Memory::MapReadOnlyRegion(
        list()->DuplicateSizeFilter());
  };
  ASSERT_TRUE(base::WriteFile(fixture, body));
  auto incomplete = reload();
  ASSERT_TRUE(incomplete);
  EXPECT_TRUE(incomplete->ReadOnlyRef().MayMatchPrefix(miss));
  ASSERT_TRUE(base::WriteFile(dir.GetPath().AppendASCII(kHashB), "b"));
  auto verified = reload();
  ASSERT_TRUE(verified);
  EXPECT_TRUE(verified->ReadOnlyRef().MayMatchPrefix(body));
  EXPECT_TRUE(verified->ReadOnlyRef().MayMatchPrefix(body.substr(0, 64) + "x"));
  EXPECT_TRUE(verified->ReadOnlyRef().MayMatchPrefix(miss.substr(0, 63)));
  EXPECT_FALSE(verified->ReadOnlyRef().MayMatchPrefix(miss));
  ASSERT_TRUE(base::WriteFile(fixture, miss));
  auto corrupt = reload();
  ASSERT_TRUE(corrupt);
  EXPECT_TRUE(corrupt->ReadOnlyRef().MayMatchPrefix(miss));
  EXPECT_TRUE(verified->ReadOnlyRef().MayMatchPrefix(miss));
  EXPECT_TRUE(list()->Find(crypto::hash::Sha256(body)));
  ASSERT_TRUE(base::WriteFile(fixture, body));
  ASSERT_TRUE(base::WriteFile(path, base::StrCat({hash, ",79,/a.js\n"})));
  auto wrong_length = reload();
  ASSERT_TRUE(wrong_length);
  EXPECT_TRUE(wrong_length->ReadOnlyRef().MayMatchPrefix(miss));
}

TEST_F(ContentHashListTest, SkipsMalformedLines) {
  list()->Load(base::StrCat({
      "nothex,1,/a.js\n",  // bad hash
      kHashA,
      ",0,/a.js\n",  // zero size
      kHashA,
      ",abc,/a.js\n",  // bad size
      kHashA,
      ",1,a.js\n",  // path not absolute
      kHashA,
      ",1\n",  // missing field
      kHashB,
      ",7,/b.js\n",  // valid
  }));
  EXPECT_FALSE(list()->Find(crypto::hash::Sha256("a")));
  EXPECT_TRUE(list()->Find(crypto::hash::Sha256("b")));
  EXPECT_EQ(7u, list()->max_size());
}

TEST_F(ContentHashListTest, ParsesHostAndPath) {
  list()->Load(
      base::StrCat({kHashA, ",1,www.google-analytics.com/analytics.js\n",
                    kHashB, ",1,/analytics.js\n"}));

  const auto* a = list()->Find(crypto::hash::Sha256("a"));
  ASSERT_TRUE(a);
  EXPECT_EQ("www.google-analytics.com", a->canonical_host);
  EXPECT_EQ("/analytics.js", a->canonical_path);

  // Path-only, as before.
  const auto* b = list()->Find(crypto::hash::Sha256("b"));
  ASSERT_TRUE(b);
  EXPECT_EQ("", b->canonical_host);
  EXPECT_EQ("/analytics.js", b->canonical_path);
}

TEST_F(ContentHashListTest, RejectsInvalidHosts) {
  for (const char* canonical : {
           "a.com",              // no path
           "a.com:8080/a.js",    // port
           "[::1]/a.js",         // ':'
           "user@a.com/a.js",    // credentials
           "a b.com/a.js",       // whitespace
           "a\tb.com/a.js",      // whitespace
           "A.com/a.js",         // canonicalizes to a.com
           "a%2Ecom/a.js",       // canonicalizes to a.com
           "b\xC3\xBC.de/a.js",  // canonicalizes to punycode
           "a.com?x/a.js",       // GURL host is a.com
           "a.com#x/a.js",       // GURL host is a.com
           "a.com\\x/a.js",      // GURL host is a.com
           "a<b.com/a.js",       // invalid host
       }) {
    SCOPED_TRACE(canonical);
    list()->Load(base::StrCat({kHashA, ",1,", canonical, "\n"}));
    EXPECT_FALSE(list()->Find(crypto::hash::Sha256("a")));
  }
}

TEST_F(ContentHashListTest, RejectsWrongLengthHash) {
  list()->Load(base::StrCat({kHashA, ",1,/a.js\n"}));
  const auto hash = crypto::hash::Sha256("a");
  EXPECT_FALSE(list()->Find(base::span(hash).first(16u)));
}

TEST_F(ContentHashListTest, NotifiesObserversAndClears) {
  CountingObserver observer;
  base::ScopedObservation<ContentHashList, ContentHashList::Observer>
      observation(&observer);
  observation.Observe(list());

  list()->Load(base::StrCat({kHashA, ",1,/a.js\n"}));
  EXPECT_EQ(1, observer.count);

  list()->Load("");
  EXPECT_EQ(2, observer.count);
  EXPECT_EQ(0u, list()->max_size());
  EXPECT_FALSE(list()->Find(crypto::hash::Sha256("a")));
}

}  // namespace brave_shields

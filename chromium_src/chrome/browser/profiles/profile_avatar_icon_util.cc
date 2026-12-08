// Copyright (c) 2019 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/browser/profiles/profile_avatar_icon_util.h"

#include <array>

#include "base/check_op.h"
#include "base/values.h"
#include "brave/grit/brave_generated_resources.h"
#include "build/build_config.h"
#include "chrome/grit/theme_resources.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/native_theme/native_theme.h"

#if !BUILDFLAG(IS_ANDROID)
#include "brave/grit/brave_theme_resources.h"
#endif

namespace gfx {
struct VectorIcon;
}  // namespace gfx

// First, define anything that patches will rely on.
namespace profiles {

// Defined in //brave/browser/profiles:chromium_impl.
const gfx::VectorIcon& GetBraveGuestAvatarIcon();

struct IconResourceInfo;

// Brave's entry for a default avatar index, or null for upstream's.
const IconResourceInfo* GetBraveDefaultAvatarIconResourceInfo(size_t index);

size_t GetBraveAvatarIconStartIndex();

}  // namespace profiles

#include <chrome/browser/profiles/profile_avatar_icon_util.cc>

namespace profiles {

size_t GetBraveAvatarIconStartIndex() {
  return kDefaultAvatarIconsCount - kBraveDefaultAvatarIconsCount;
}

const IconResourceInfo* GetBraveDefaultAvatarIconResourceInfo(size_t index) {
#if BUILDFLAG(IS_CHROMEOS) || BUILDFLAG(IS_ANDROID)
  return nullptr;
#else
  if (index < GetBraveAvatarIconStartIndex()) {
    return nullptr;
  }
  index -= GetBraveAvatarIconStartIndex();
  CHECK_LT(index, kBraveDefaultAvatarIconsCount);
  // Keep the chromium naming style for compatibility with format compare
  // methods, such as profile::IsDefaultAvatarIconUrl.
  // The ID suffixes should be the only thing that needs to change in this file
  // if the chromium list grows in size.
  // Generated via zsh:
  //   > declare -i a=56
  //   > for file in $(cat < avatarlist); do echo "{IDR_PROFILE_AVATAR_$a,
  //       \"$file\", IDS_BRAVE_AVATAR_LABEL_$a},"; a=a+1 done | pbcopy
  static constexpr auto kResourceInfo =
      std::to_array<IconResourceInfo, kBraveDefaultAvatarIconsCount>(
          {{IDR_PROFILE_AVATAR_56, "avatar_edgy_brave.png",
            IDS_BRAVE_AVATAR_LABEL_56},
           {IDR_PROFILE_AVATAR_57, "avatar_edgy_ocean.png",
            IDS_BRAVE_AVATAR_LABEL_57},
           {IDR_PROFILE_AVATAR_58, "avatar_edgy_grass.png",
            IDS_BRAVE_AVATAR_LABEL_58},
           {IDR_PROFILE_AVATAR_59, "avatar_edgy_corn.png",
            IDS_BRAVE_AVATAR_LABEL_59},
           {IDR_PROFILE_AVATAR_60, "avatar_edgy_royal.png",
            IDS_BRAVE_AVATAR_LABEL_60},
           {IDR_PROFILE_AVATAR_61, "avatar_edgy_ninja.png",
            IDS_BRAVE_AVATAR_LABEL_61},
           {IDR_PROFILE_AVATAR_62, "avatar_paladin_rewards.png",
            IDS_BRAVE_AVATAR_LABEL_62},
           {IDR_PROFILE_AVATAR_63, "avatar_paladin_brave.png",
            IDS_BRAVE_AVATAR_LABEL_63},
           {IDR_PROFILE_AVATAR_64, "avatar_paladin_ocean.png",
            IDS_BRAVE_AVATAR_LABEL_64},
           {IDR_PROFILE_AVATAR_65, "avatar_paladin_grass.png",
            IDS_BRAVE_AVATAR_LABEL_65},
           {IDR_PROFILE_AVATAR_66, "avatar_paladin_corn.png",
            IDS_BRAVE_AVATAR_LABEL_66},
           {IDR_PROFILE_AVATAR_67, "avatar_paladin_royal.png",
            IDS_BRAVE_AVATAR_LABEL_67},
           {IDR_PROFILE_AVATAR_68, "avatar_paladin_ninja.png",
            IDS_BRAVE_AVATAR_LABEL_68},
           {IDR_PROFILE_AVATAR_69, "avatar_gleam_rewards.png",
            IDS_BRAVE_AVATAR_LABEL_69},
           {IDR_PROFILE_AVATAR_70, "avatar_gleam_brave.png",
            IDS_BRAVE_AVATAR_LABEL_70},
           {IDR_PROFILE_AVATAR_71, "avatar_gleam_ocean.png",
            IDS_BRAVE_AVATAR_LABEL_71},
           {IDR_PROFILE_AVATAR_72, "avatar_gleam_grass.png",
            IDS_BRAVE_AVATAR_LABEL_72},
           {IDR_PROFILE_AVATAR_73, "avatar_gleam_corn.png",
            IDS_BRAVE_AVATAR_LABEL_73},
           {IDR_PROFILE_AVATAR_74, "avatar_gleam_royal.png",
            IDS_BRAVE_AVATAR_LABEL_74},
           {IDR_PROFILE_AVATAR_75, "avatar_gleam_ninja.png",
            IDS_BRAVE_AVATAR_LABEL_75},
           {IDR_PROFILE_AVATAR_76, "avatar_oval_rewards.png",
            IDS_BRAVE_AVATAR_LABEL_76},
           {IDR_PROFILE_AVATAR_77, "avatar_oval_brave.png",
            IDS_BRAVE_AVATAR_LABEL_77},
           {IDR_PROFILE_AVATAR_78, "avatar_oval_ocean.png",
            IDS_BRAVE_AVATAR_LABEL_78},
           {IDR_PROFILE_AVATAR_79, "avatar_oval_grass.png",
            IDS_BRAVE_AVATAR_LABEL_79},
           {IDR_PROFILE_AVATAR_80, "avatar_oval_corn.png",
            IDS_BRAVE_AVATAR_LABEL_80},
           {IDR_PROFILE_AVATAR_81, "avatar_oval_royal.png",
            IDS_BRAVE_AVATAR_LABEL_81},
           {IDR_PROFILE_AVATAR_82, "avatar_oval_ninja.png",
            IDS_BRAVE_AVATAR_LABEL_82},
           {IDR_PROFILE_AVATAR_83, "avatar_bonbon_rewards.png",
            IDS_BRAVE_AVATAR_LABEL_83},
           {IDR_PROFILE_AVATAR_84, "avatar_bonbon_brave.png",
            IDS_BRAVE_AVATAR_LABEL_84},
           {IDR_PROFILE_AVATAR_85, "avatar_bonbon_ocean.png",
            IDS_BRAVE_AVATAR_LABEL_85},
           {IDR_PROFILE_AVATAR_86, "avatar_bonbon_grass.png",
            IDS_BRAVE_AVATAR_LABEL_86},
           {IDR_PROFILE_AVATAR_87, "avatar_bonbon_corn.png",
            IDS_BRAVE_AVATAR_LABEL_87},
           {IDR_PROFILE_AVATAR_88, "avatar_bonbon_royal.png",
            IDS_BRAVE_AVATAR_LABEL_88},
           {IDR_PROFILE_AVATAR_89, "avatar_bonbon_ninja.png",
            IDS_BRAVE_AVATAR_LABEL_89}});
  static_assert((kResourceInfo[kBraveDefaultAvatarIconsCount - 1].resource_id ==
                 IDR_PROFILE_AVATAR_89),
                "IconResourceInfo entries for Brave avatars is less than"
                "kBraveDefaultAvatarIconsCount but should be the same.");
  return &kResourceInfo[index];
#endif
}

}  // namespace profiles

/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ntp_background_images/browser/sponsored_content/new_tab_takeover/ntp_sponsored_content_data.h"

#include "base/check.h"
#include "base/containers/fixed_flat_map.h"
#include "base/containers/map_util.h"
#include "base/debug/crash_logging.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/notreached.h"
#include "base/strings/string_util.h"
#include "base/types/optional_util.h"
#include "base/uuid.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/ntp_background_images/browser/url_constants.h"
#include "content/public/common/url_constants.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/components/brave_ads/core/public/common/url/url_util.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

namespace ntp_background_images {

namespace {

constexpr int kExpectedSchemaVersion = 2;
constexpr int kExpectedCampaignVersion = 1;

constexpr char kCampaignVersionKey[] = "version";
constexpr char kCreativeSetsKey[] = "creativeSets";
constexpr char kCreativeSetIdKey[] = "creativeSetId";
constexpr char kCreativesKey[] = "creatives";
constexpr char kCreativeInstanceIdKey[] = "creativeInstanceId";
constexpr char kCreativeCompanyNameKey[] = "companyName";
constexpr char kCreativeAltKey[] = "alt";
constexpr char kCreativeTargetUrlKey[] = "targetUrl";
constexpr char kWallpaperKey[] = "wallpaper";
constexpr char kStaticNewTabTakeoverWallpaperRelativeUrlKey[] = "relativeUrl";
constexpr char kStaticNewTabTakeoverWallpaperFocalPointXKey[] = "focalPoint.x";
constexpr char kStaticNewTabTakeoverWallpaperFocalPointYKey[] = "focalPoint.y";
constexpr char kStaticNewTabTakeoverWallpaperButtonImageRelativeUrlKey[] =
    "button.image.relativeUrl";
constexpr char kDynamicNewTabTakeoverWallpaperRelativeUrlKey[] = "relativeUrl";

// Normalizes `relative_url` to a `FilePath` and validates that it is a valid
// relative path. Returns `std::nullopt` otherwise.
std::optional<base::FilePath> MaybeNormalizeRelativeUrl(
    const std::string& relative_url) {
  if (relative_url.find(':') != std::string::npos) {
    // Windows alternate data streams are not supported.
    return std::nullopt;
  }
  const base::FilePath relative_file_path =
      base::FilePath::FromUTF8Unsafe(relative_url).NormalizePathSeparators();
  if (relative_file_path.ReferencesParent() ||
      relative_file_path.IsAbsolute() || relative_file_path.IsNetwork()) {
    // Path traversal, absolute or network paths are not supported.
    return std::nullopt;
  }
  return relative_file_path;
}

std::optional<std::string> ToString(WallpaperType wallpaper_type) {
  switch (wallpaper_type) {
    case WallpaperType::kStaticNewTabTakeover: {
      return kStaticNewTabTakeoverWallpaperType;
    }

    case WallpaperType::kDynamicNewTabTakeover: {
      return kDynamicNewTabTakeoverWallpaperType;
    }
  }

  return std::nullopt;
}

constexpr auto kStringToCampaignTypeMap =
    base::MakeFixedFlatMap<std::string_view,
                           brave_ads::mojom::NewTabPageAdCampaignType>(
        {{"free", brave_ads::mojom::NewTabPageAdCampaignType::kFree},
         {"paid", brave_ads::mojom::NewTabPageAdCampaignType::kPaid},
         {"barter", brave_ads::mojom::NewTabPageAdCampaignType::kBarter},
         {"make_good", brave_ads::mojom::NewTabPageAdCampaignType::kMakeGood},
         {"house", brave_ads::mojom::NewTabPageAdCampaignType::kHouse},
         {"cause", brave_ads::mojom::NewTabPageAdCampaignType::kCause},
         {"fixed", brave_ads::mojom::NewTabPageAdCampaignType::kFixed},
         {"trial", brave_ads::mojom::NewTabPageAdCampaignType::kTrial},
         {"preemptive",
          brave_ads::mojom::NewTabPageAdCampaignType::kPreemptive},
         {"affiliate", brave_ads::mojom::NewTabPageAdCampaignType::kAffiliate},
         {"survey", brave_ads::mojom::NewTabPageAdCampaignType::kSurvey},
         {"product", brave_ads::mojom::NewTabPageAdCampaignType::kProduct}});

brave_ads::mojom::NewTabPageAdCampaignType ParseCampaignType(
    const std::string& campaign_type) {
  // Campaigns predating this field, or carrying a type this browser version
  // does not yet recognize, are treated as paid.
  return base::OptionalFromPtr(
             base::FindOrNull(kStringToCampaignTypeMap, campaign_type))
      .value_or(brave_ads::mojom::NewTabPageAdCampaignType::kPaid);
}

std::optional<Campaign> MaybeParseCampaign(
    const base::DictValue& dict,
    const base::FilePath& installed_dir) {
  Campaign campaign;

  std::optional<int> campaign_version = dict.FindInt(kCampaignVersionKey);
  if (campaign_version != kExpectedCampaignVersion) {
    // Currently, only version 2 is supported. Update this code to maintain
    // backwards compatibility when adding new schema versions.
    return std::nullopt;
  }

  const std::string* const campaign_id = dict.FindString(kCampaignIdKey);
  if (!campaign_id) {
    // Campaign ID is required.
    return std::nullopt;
  }
  campaign.id = *campaign_id;

  campaign.type = brave_ads::mojom::NewTabPageAdCampaignType::kPaid;
  if (const std::string* const campaign_type =
          dict.FindString(kCampaignTypeKey)) {
    campaign.type = ParseCampaignType(*campaign_type);
  }

  brave_ads::mojom::NewTabPageAdMetricType metric_type =
      brave_ads::mojom::NewTabPageAdMetricType::kConfirmation;
  if (const std::string* const metrics = dict.FindString(kCampaignMetricsKey)) {
    if (*metrics == "disabled") {
      metric_type = brave_ads::mojom::NewTabPageAdMetricType::kDisabled;
    } else if (*metrics == "confirmation") {
      metric_type = brave_ads::mojom::NewTabPageAdMetricType::kConfirmation;
    }
  }

  const base::ListValue* const creative_sets = dict.FindList(kCreativeSetsKey);
  if (!creative_sets) {
    // Creative sets are required.
    return std::nullopt;
  }

  for (const auto& creative_set_value : *creative_sets) {
    const base::DictValue* const creative_set_dict =
        creative_set_value.GetIfDict();
    if (!creative_set_dict) {
      // Invalid creative set.
      continue;
    }

    const std::string* const creative_set_id =
        creative_set_dict->FindString(kCreativeSetIdKey);
    if (!creative_set_id) {
      // Creative set ID is required.
      continue;
    }

    const base::ListValue* const creatives =
        creative_set_dict->FindList(kCreativesKey);
    if (!creatives) {
      // Creative are required.
      continue;
    }

    for (const auto& creative_value : *creatives) {
      Creative creative;

      const base::DictValue* const creative_dict = creative_value.GetIfDict();
      if (!creative_dict) {
        // Invalid creative.
        continue;
      }

      const std::string* const creative_instance_id =
          creative_dict->FindString(kCreativeInstanceIdKey);
      if (!creative_instance_id) {
        // Creative instance ID is required.
        continue;
      }
      creative.creative_instance_id = *creative_instance_id;

      const std::string* const company_name =
          creative_dict->FindString(kCreativeCompanyNameKey);
      if (!company_name) {
        // Company name is required.
        continue;
      }
      creative.logo.company_name = *company_name;

      const std::string* const alt = creative_dict->FindString(kCreativeAltKey);
      if (!alt) {
        // Alt is required.
        continue;
      }
      creative.logo.alt_text = *alt;

      const std::string* const target_url =
          creative_dict->FindString(kCreativeTargetUrlKey);
      if (!target_url) {
        // Target URL is required.
        continue;
      }
      creative.logo.destination_url = *target_url;
#if BUILDFLAG(ENABLE_BRAVE_ADS)
      if (!brave_ads::ShouldSupportUrl(GURL(creative.logo.destination_url))) {
        // Target URL is not supported.
        continue;
      }
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

      // Wallpaper.
      const base::DictValue* const wallpaper_dict =
          creative_dict->FindDict(kWallpaperKey);
      if (!wallpaper_dict) {
        // Wallpaper is required.
        continue;
      }

      const std::string* const wallpaper_type =
          wallpaper_dict->FindString(kWallpaperTypeKey);
      if (!wallpaper_type) {
        // Wallpaper type is required.
        continue;
      }

      if (*wallpaper_type == kStaticNewTabTakeoverWallpaperType) {
        // Static new tab takeover.
        creative.wallpaper_type = WallpaperType::kStaticNewTabTakeover;

        const std::string* const relative_url = wallpaper_dict->FindString(
            kStaticNewTabTakeoverWallpaperRelativeUrlKey);
        if (!relative_url) {
          // Relative url is required.
          continue;
        }
        std::optional<base::FilePath> relative_file_path =
            MaybeNormalizeRelativeUrl(*relative_url);
        if (!relative_file_path) {
          // Path traversal or invalid path, deny access.
          continue;
        }
        creative.file_path = installed_dir.Append(*relative_file_path);
        const std::string creative_url_string = base::ReplaceStringPlaceholders(
            "$1://$2/$3",
            {content::kChromeUIScheme, kNewTabTakeoverWallpaperHost,
             *relative_url},
            nullptr);
        creative.url = GURL(creative_url_string);

        // Focal point (optional).
        const int focal_point_x =
            wallpaper_dict
                ->FindIntByDottedPath(
                    kStaticNewTabTakeoverWallpaperFocalPointXKey)
                .value_or(0);
        const int focal_point_y =
            wallpaper_dict
                ->FindIntByDottedPath(
                    kStaticNewTabTakeoverWallpaperFocalPointYKey)
                .value_or(0);
        creative.focal_point = {focal_point_x, focal_point_y};

        // Button.
        const std::string* const button_image_relative_url =
            wallpaper_dict->FindStringByDottedPath(
                kStaticNewTabTakeoverWallpaperButtonImageRelativeUrlKey);
        if (!button_image_relative_url) {
          // Relative url is required.
          continue;
        }
        std::optional<base::FilePath> relative_button_image_path =
            MaybeNormalizeRelativeUrl(*button_image_relative_url);
        if (!relative_button_image_path) {
          // Path traversal or invalid path, deny access.
          continue;
        }
        creative.logo.image_file =
            installed_dir.Append(*relative_button_image_path);
        creative.logo.image_url = base::ReplaceStringPlaceholders(
            "$1://$2/$3",
            {content::kChromeUIScheme, kNewTabTakeoverWallpaperHost,
             *button_image_relative_url},
            nullptr);
      } else if (*wallpaper_type == kDynamicNewTabTakeoverWallpaperType) {
        // Dynamic new tab takeover.
        creative.wallpaper_type = WallpaperType::kDynamicNewTabTakeover;

        const std::string* const relative_url = wallpaper_dict->FindString(
            kDynamicNewTabTakeoverWallpaperRelativeUrlKey);
        if (!relative_url) {
          // Relative url is required.
          continue;
        }
        std::optional<base::FilePath> relative_file_path =
            MaybeNormalizeRelativeUrl(*relative_url);
        if (!relative_file_path) {
          // Path traversal or invalid path, deny access.
          continue;
        }
        creative.file_path = installed_dir.Append(*relative_file_path);
        creative.url = GURL(kNTPDynamicNewTabTakeoverUrl + *relative_url);
      } else {
        // Unknown wallpaper type.
        continue;
      }

      creative.metric_type = metric_type;

      campaign.creatives.push_back(creative);
    }
  }

  if (campaign.creatives.empty()) {
    // At least one creative is required.
    return std::nullopt;
  }

  return campaign;
}

bool CreativeFileByRelativeUrlExists(const std::string& relative_url,
                                     const base::FilePath& installed_dir,
                                     bool installed_dir_exists,
                                     const base::DictValue& creative_dict) {
  std::optional<base::FilePath> relative_file_path =
      MaybeNormalizeRelativeUrl(relative_url);
  if (!relative_file_path) {
    // Path traversal or invalid path, deny access.
    return false;
  }

  if (!installed_dir_exists) {
    // Usually a benign mid-filter uninstall race, but could also mask a
    // packaging bug where `installed_dir` itself is wrong.
    VLOG(6) << "Sponsored content installed directory does not exist at "
            << installed_dir;
    return false;
  }

  if (base::PathExists(installed_dir.Append(*relative_file_path))) {
    return true;
  }

  SCOPED_CRASH_KEY_STRING64("Issue55874", "component_id",
                            installed_dir.DirName().BaseName().AsUTF8Unsafe());
  SCOPED_CRASH_KEY_STRING64("Issue55874", "component_version",
                            installed_dir.BaseName().AsUTF8Unsafe());
  if (const std::string* const creative_instance_id =
          creative_dict.FindString(kCreativeInstanceIdKey)) {
    SCOPED_CRASH_KEY_STRING64("Issue55874", "creative_instance_id",
                              *creative_instance_id);
  }
  SCOPED_CRASH_KEY_STRING64("Issue55874", "relative_url", relative_url);
  SCOPED_CRASH_KEY_STRING64(
      "Issue55874", "failure_reason",
      "Creative file is missing when the component loads");
  DUMP_WILL_BE_NOTREACHED();
  return false;
}

bool CreativeFilesExist(const base::DictValue& creative_dict,
                        const base::FilePath& installed_dir,
                        bool installed_dir_exists) {
  const base::DictValue* const wallpaper =
      creative_dict.FindDict(kWallpaperKey);
  if (!wallpaper) {
    return true;
  }

  const std::string* const wallpaper_type =
      wallpaper->FindString(kWallpaperTypeKey);
  if (!wallpaper_type) {
    return true;
  }

  if (*wallpaper_type == kDynamicNewTabTakeoverWallpaperType) {
    const std::string* const dynamic_relative_url =
        wallpaper->FindString(kDynamicNewTabTakeoverWallpaperRelativeUrlKey);
    if (dynamic_relative_url &&
        !CreativeFileByRelativeUrlExists(*dynamic_relative_url, installed_dir,
                                         installed_dir_exists, creative_dict)) {
      return false;
    }
  } else if (*wallpaper_type == kStaticNewTabTakeoverWallpaperType) {
    const std::string* const static_relative_url =
        wallpaper->FindStringByDottedPath(
            kStaticNewTabTakeoverWallpaperRelativeUrlKey);
    if (static_relative_url &&
        !CreativeFileByRelativeUrlExists(*static_relative_url, installed_dir,
                                         installed_dir_exists, creative_dict)) {
      return false;
    }

    const std::string* const button_image_relative_url =
        wallpaper->FindStringByDottedPath(
            kStaticNewTabTakeoverWallpaperButtonImageRelativeUrlKey);
    if (button_image_relative_url &&
        !CreativeFileByRelativeUrlExists(*button_image_relative_url,
                                         installed_dir, installed_dir_exists,
                                         creative_dict)) {
      return false;
    }
  }

  return true;
}

void FilterCreativeSet(base::DictValue& dict,
                       const base::FilePath& installed_dir,
                       bool installed_dir_exists) {
  base::ListValue* const creative_list = dict.FindList(kCreativesKey);
  if (!creative_list) {
    return;
  }

  creative_list->EraseIf([&](const base::Value& creative_value) {
    const base::DictValue* const creative_dict = creative_value.GetIfDict();
    return !creative_dict || !CreativeFilesExist(*creative_dict, installed_dir,
                                                 installed_dir_exists);
  });
}

}  // namespace

void FilterCampaigns(base::DictValue& dict,
                     const base::FilePath& installed_dir) {
  base::ListValue* const list = dict.FindList(kCampaignsKey);
  if (!list) {
    return;
  }

  // Checked once, since `installed_dir` cannot change mid-filter.
  const bool installed_dir_exists = base::PathExists(installed_dir);

  for (auto& campaign_value : *list) {
    base::DictValue* const campaign_dict = campaign_value.GetIfDict();
    if (!campaign_dict) {
      continue;
    }

    const std::string* const campaign_id =
        campaign_dict->FindString(kCampaignIdKey);
    if (!campaign_id || campaign_id->empty()) {
      continue;
    }

    base::ListValue* const creative_set_list =
        campaign_dict->FindList(kCreativeSetsKey);
    if (!creative_set_list) {
      continue;
    }

    for (auto& creative_set_value : *creative_set_list) {
      if (base::DictValue* const creative_set_dict =
              creative_set_value.GetIfDict()) {
        FilterCreativeSet(*creative_set_dict, installed_dir,
                          installed_dir_exists);
      }
    }

    creative_set_list->EraseIf([](const base::Value& creative_set_value) {
      const base::DictValue* const creative_set_dict =
          creative_set_value.GetIfDict();
      if (!creative_set_dict) {
        return true;
      }
      const base::ListValue* const creative_list =
          creative_set_dict->FindList(kCreativesKey);
      return !creative_list || creative_list->empty();
    });
  }

  list->EraseIf([](const base::Value& campaign_value) {
    const base::DictValue* const campaign_dict = campaign_value.GetIfDict();
    if (!campaign_dict) {
      return true;
    }
    const base::ListValue* const creative_set_list =
        campaign_dict->FindList(kCreativeSetsKey);
    return !creative_set_list || creative_set_list->empty();
  });
}

Logo::Logo() = default;

Logo::Logo(const Logo& other) = default;

Logo& Logo::operator=(const Logo& other) = default;

Logo::Logo(Logo&& other) noexcept = default;

Logo& Logo::operator=(Logo&& other) noexcept = default;

Logo::~Logo() = default;

Creative::Creative() = default;
Creative::Creative(WallpaperType wallpaper_type,
                   const base::FilePath& file_path,
                   const gfx::Point& point,
                   const Logo& test_logo,
                   const std::string& creative_instance_id)
    : wallpaper_type(wallpaper_type),
      file_path(file_path),
      focal_point(point),
      creative_instance_id(creative_instance_id),
      logo(test_logo) {}

Creative::Creative(const Creative& other) = default;

Creative& Creative::operator=(const Creative& other) = default;

Creative::Creative(Creative&& other) noexcept = default;

Creative& Creative::operator=(Creative&& other) noexcept = default;

Creative::~Creative() = default;

Campaign::Campaign() = default;

Campaign::Campaign(const Campaign&) = default;

Campaign& Campaign::operator=(const Campaign&) = default;

Campaign::Campaign(Campaign&& other) noexcept = default;

Campaign& Campaign::operator=(Campaign&& other) noexcept = default;

Campaign::~Campaign() = default;

bool Campaign::IsValid() const {
  return !creatives.empty();
}

NTPSponsoredContentData::NTPSponsoredContentData() = default;
NTPSponsoredContentData::NTPSponsoredContentData(
    const base::DictValue& dict,
    const base::FilePath& installed_dir)
    : NTPSponsoredContentData() {
  std::optional<int> schema_version = dict.FindInt(kSchemaVersionKey);
  if (schema_version != kExpectedSchemaVersion) {
    // Currently, only version 1 is supported. Update this code to maintain.
    return;
  }

  url_prefix = absl::StrFormat("%s://%s/", content::kChromeUIScheme,
                               kNewTabTakeoverWallpaperHost);
  url_prefix += kSponsoredImagesPath;

  if (const base::ListValue* const value = dict.FindList(kCampaignsKey)) {
    ParseCampaigns(*value, installed_dir);
  }
}

NTPSponsoredContentData::NTPSponsoredContentData(
    const NTPSponsoredContentData& data) = default;

NTPSponsoredContentData& NTPSponsoredContentData::operator=(
    const NTPSponsoredContentData& data) = default;

NTPSponsoredContentData::NTPSponsoredContentData(
    NTPSponsoredContentData&& other) noexcept = default;

NTPSponsoredContentData& NTPSponsoredContentData::operator=(
    NTPSponsoredContentData&& other) noexcept = default;

NTPSponsoredContentData::~NTPSponsoredContentData() = default;

void NTPSponsoredContentData::ParseCampaigns(
    const base::ListValue& list,
    const base::FilePath& installed_dir) {
  for (const auto& value : list) {
    const base::DictValue* const dict = value.GetIfDict();
    if (!dict) {
      // Invalid campaign.
      continue;
    }

    if (std::optional<Campaign> campaign =
            MaybeParseCampaign(*dict, installed_dir)) {
      campaigns.push_back(*campaign);
    }
  }
}

bool NTPSponsoredContentData::IsValid() const {
  return !campaigns.empty();
}

const Creative* NTPSponsoredContentData::GetCreativeByInstanceId(
    const std::string& creative_instance_id) const {
  // O(n) is fine given the small number of campaigns and creatives.
  for (const Campaign& campaign : campaigns) {
    for (const Creative& creative : campaign.creatives) {
      if (creative.creative_instance_id == creative_instance_id) {
        return &creative;
      }
    }
  }
  SCOPED_CRASH_KEY_STRING64("Issue50267", "creative_instance_id",
                            creative_instance_id);
  SCOPED_CRASH_KEY_STRING64("Issue50267", "failure_reason",
                            "Failed to get creative by instance id");
  DUMP_WILL_BE_NOTREACHED();
  return nullptr;
}

std::optional<base::DictValue> NTPSponsoredContentData::MaybeGetBackgroundAt(
    size_t campaign_index,
    size_t creative_index) const {
  CHECK(campaign_index < campaigns.size());
  CHECK(creative_index < campaigns[campaign_index].creatives.size());

  const Campaign& campaign = campaigns[campaign_index];

  const Creative& creative = campaign.creatives[creative_index];

  std::optional<std::string> wallpaper_type = ToString(creative.wallpaper_type);
  if (!wallpaper_type) {
    // Unknown wallpaper type.
    return std::nullopt;
  }

  return base::DictValue()
      .Set(kCampaignIdKey, campaign.id)
      .Set(kCreativeInstanceIDKey, creative.creative_instance_id)
      .Set(kIsSponsoredKey, true)
      .Set(kIsBackgroundKey, false)
      .Set(kWallpaperIDKey, base::Uuid::GenerateRandomV4().AsLowercaseString())
      .Set(kWallpaperMetricTypeKey, static_cast<int>(creative.metric_type))
      .Set(kWallpaperURLKey, creative.url.spec())
      .Set(kWallpaperFilePathKey, creative.file_path.AsUTF8Unsafe())
      .Set(kWallpaperFocalPointXKey, creative.focal_point.x())
      .Set(kWallpaperFocalPointYKey, creative.focal_point.y())
      .Set(kLogoKey,
           base::DictValue()
               .Set(kImageKey, creative.logo.image_url)
               .Set(kImagePathKey, creative.logo.image_file.AsUTF8Unsafe())
               .Set(kCompanyNameKey, creative.logo.company_name)
               .Set(kAltKey, creative.logo.alt_text)
               .Set(kDestinationURLKey, creative.logo.destination_url))
      .Set(kWallpaperTypeKey, *wallpaper_type)
      .Set(kShouldDisplayNewTabTakeoverDisclosureKey,
           campaign.type !=
               brave_ads::mojom::NewTabPageAdCampaignType::kProduct);
}

std::optional<base::DictValue> NTPSponsoredContentData::MaybeGetBackground(
    const brave_ads::mojom::NewTabPageAdInfo& ad) {
  // Find campaign
  size_t campaign_index = 0;
  for (; campaign_index != campaigns.size(); ++campaign_index) {
    if (campaigns[campaign_index].id == ad.campaign_id) {
      break;
    }
  }
  if (campaign_index == campaigns.size()) {
    VLOG(0) << "The ad campaign wasn't found in the NTP sponsored images data: "
            << ad.campaign_id;
    return std::nullopt;
  }

  const auto& creatives = campaigns[campaign_index].creatives;
  size_t creative_index = 0;
  for (; creative_index != creatives.size(); ++creative_index) {
    if (creatives[creative_index].creative_instance_id ==
        ad.creative_instance_id) {
      break;
    }
  }
  if (creative_index == creatives.size()) {
    VLOG(0) << "Creative instance wasn't found in NTP sponsored images data: "
            << ad.creative_instance_id;
    return std::nullopt;
  }

  std::optional<base::DictValue> dict =
      MaybeGetBackgroundAt(campaign_index, creative_index);
  if (dict) {
    dict->Set(kWallpaperIDKey, ad.placement_id);
  }
  return dict;
}

}  // namespace ntp_background_images

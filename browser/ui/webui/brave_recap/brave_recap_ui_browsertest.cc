// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "brave/browser/resources/brave_recap/grit/brave_recap_generated_map.h"
#include "brave/components/brave_perf_predictor/common/pref_names.h"
#include "brave/components/brave_recap/common/features.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

#if !BUILDFLAG(IS_ANDROID)
#include "chrome/test/base/ui_test_utils.h"
#endif

namespace {

constexpr char kRecapUrl[] = "chrome://recap/";

constexpr char kGetHeading[] = R"(
  new Promise((resolve) => {
    const heading = document.querySelector('.slide h2')
    if (heading) {
      resolve(heading.textContent)
      return
    }
    const observer = new MutationObserver(() => {
      const heading = document.querySelector('.slide h2')
      if (heading) {
        observer.disconnect()
        resolve(heading.textContent)
      }
    })
    observer.observe(document.body, {childList: true, subtree: true})
  })
)";

// Resolves with the URLs in $1 that fail to load.
constexpr char kLoadImages[] = R"(
  Promise.all($1.map((url) => new Promise((resolve) => {
    const img = new Image()
    img.onload = () => resolve(null)
    img.onerror = () => resolve(url)
    img.src = url
  }))).then((failed) => JSON.stringify(failed.filter(Boolean)))
)";

constexpr char kWaitForShareCard[] = R"(
  new Promise((resolve) => {
    for (let i = 0; i < 10; i++) {
      window.dispatchEvent(new KeyboardEvent('keydown', {key: 'ArrowRight'}))
    }
    const rendered = () => {
      const img = document.querySelector('.card-preview img')
      return img && img.src.startsWith('blob:')
    }
    if (rendered()) {
      resolve(true)
      return
    }
    const observer = new MutationObserver(() => {
      if (rendered()) {
        observer.disconnect()
        resolve(true)
      }
    })
    observer.observe(document.body,
                     {childList: true, subtree: true, attributes: true})
  })
)";

}  // namespace

class BraveRecapUIBrowserTest : public PlatformBrowserTest {
 public:
  BraveRecapUIBrowserTest() {
    feature_list_.InitAndEnableFeature(brave_recap::features::kBraveRecap);
  }

 protected:
  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  void NavigateToRecap() {
#if BUILDFLAG(IS_ANDROID)
    ASSERT_TRUE(
        chrome_test_utils::NavigateToURL(web_contents(), GURL(kRecapUrl)));
#else
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(kRecapUrl)));
#endif
    ASSERT_TRUE(content::WaitForLoadStop(web_contents()));
  }

  std::string GetLoadTimeString(const std::string& key) {
    return content::EvalJs(web_contents(),
                           "loadTimeData.getString('" + key + "')")
        .ExtractString();
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(BraveRecapUIBrowserTest, ShowsLifetimeStats) {
  PrefService* prefs = GetProfile()->GetPrefs();
  prefs->SetUint64(brave_shields::prefs::kAdsBlocked, 1000);
  prefs->SetUint64(brave_shields::prefs::kTrackersBlocked, 234);
  prefs->SetUint64(brave_perf_predictor::prefs::kBandwidthSavedBytes, 5678);

  NavigateToRecap();
  ASSERT_TRUE(web_contents()->GetWebUI());

  EXPECT_EQ("1234", GetLoadTimeString("adsBlocked"));
  EXPECT_EQ("5678", GetLoadTimeString("bandwidthSavedBytes"));
  EXPECT_EQ("Your Brave Shields recap is here!",
            content::EvalJs(web_contents(), kGetHeading));
}

IN_PROC_BROWSER_TEST_F(BraveRecapUIBrowserTest, ShowsEmptyStateWithoutStats) {
  NavigateToRecap();
  EXPECT_EQ("0", GetLoadTimeString("adsBlocked"));
  EXPECT_EQ("Nothing to recap yet",
            content::EvalJs(web_contents(), kGetHeading));
}

IN_PROC_BROWSER_TEST_F(BraveRecapUIBrowserTest, RendersShareCard) {
  GetProfile()->GetPrefs()->SetUint64(brave_shields::prefs::kAdsBlocked, 1000);
  NavigateToRecap();
  EXPECT_EQ(true, content::EvalJs(web_contents(), kWaitForShareCard));
}

// A cross-origin logo would taint the canvas and break exporting the card.
IN_PROC_BROWSER_TEST_F(BraveRecapUIBrowserTest, LogoDoesNotTaintCanvas) {
  NavigateToRecap();
  EXPECT_EQ(true, content::EvalJs(web_contents(), R"(
    new Promise((resolve) => {
      const img = new Image()
      img.onload = () => {
        const canvas = document.createElement('canvas')
        canvas.getContext('2d').drawImage(img, 0, 0)
        try {
          canvas.toDataURL()
          resolve(true)
        } catch (e) {
          resolve(e.name)
        }
      }
      img.onerror = () => resolve('load failed')
      img.src = '/brave-icon.svg'
    })
  )"));
}

IN_PROC_BROWSER_TEST_F(BraveRecapUIBrowserTest, LoadsAllImages) {
  NavigateToRecap();
  // Webpack bundles every image, so the generated resources list them all.
  base::ListValue images;
  for (const auto& resource : kBraveRecapGenerated) {
    if (std::string_view(resource.path).ends_with(".webp")) {
      images.Append(resource.path);
    }
  }
  EXPECT_EQ(6u, images.size());
  EXPECT_EQ("[]",
            content::EvalJs(web_contents(),
                            content::JsReplace(
                                kLoadImages, base::Value(std::move(images)))));
}

IN_PROC_BROWSER_TEST_F(BraveRecapUIBrowserTest, UnavailableInPrivateProfile) {
  GetProfile()->GetPrefs()->SetUint64(brave_shields::prefs::kAdsBlocked, 1000);

  // Created directly so desktop's navigator can't move it to a regular window.
  std::unique_ptr<content::WebContents> private_contents =
      content::WebContents::Create(content::WebContents::CreateParams(
          GetProfile()->GetPrimaryOTRProfile(/*create_if_needed=*/true)));
  EXPECT_FALSE(content::NavigateToURL(private_contents.get(), GURL(kRecapUrl)));
  EXPECT_FALSE(private_contents->GetWebUI());
}

class BraveRecapUIDisabledBrowserTest : public PlatformBrowserTest {
 public:
  BraveRecapUIDisabledBrowserTest() {
    feature_list_.InitAndDisableFeature(brave_recap::features::kBraveRecap);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(BraveRecapUIDisabledBrowserTest, PageUnavailable) {
  content::WebContents* web_contents =
      chrome_test_utils::GetActiveWebContents(this);
  // The host is not a registered WebUI while the feature is off, so the
  // navigation commits an error page instead.
  EXPECT_FALSE(chrome_test_utils::NavigateToURL(web_contents, GURL(kRecapUrl)));
  EXPECT_FALSE(web_contents->GetWebUI());
}

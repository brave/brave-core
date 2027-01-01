/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/containers/containers_bookmark_menu_model_delegate.h"

#include <utility>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/functional/bind.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/components/containers/core/common/features.h"
#include "chrome/browser/ui/bookmarks/bookmark_utils_desktop.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "ui/compositor/compositor.h"
#include "ui/views/widget/widget.h"

namespace containers {

namespace {

// Runs `open` right away, or after the user confirms when opening many
// bookmarks, matching `bookmarks::OpenAllIfAllowed()`.
void OpenAllIfAllowed(BrowserWindowInterface* browser,
                      size_t url_count,
                      base::OnceClosure open) {
  if (url_count < bookmarks::kNumBookmarkUrlsBeforePrompting) {
    std::move(open).Run();
    return;
  }
  bookmarks::BookmarkNavigationWrapper().PromptForOpenAll(
      browser, url_count,
      base::BindOnce(
          [](base::OnceClosure open, bool confirmed) {
            if (confirmed) {
              std::move(open).Run();
            }
          },
          std::move(open)));
}

}  // namespace

ContainersBookmarkMenuModelDelegate::ContainersBookmarkMenuModelDelegate(
    BrowserWindowInterface* browser,
    std::vector<GURL> bookmark_urls)
    : browser_(browser), bookmark_urls_(std::move(bookmark_urls)) {
  CHECK(base::FeatureList::IsEnabled(features::kContainers));
}

ContainersBookmarkMenuModelDelegate::~ContainersBookmarkMenuModelDelegate() =
    default;

void ContainersBookmarkMenuModelDelegate::OnContainerSelected(
    const mojom::ContainerPtr& container) {
  CHECK(browser_);
  if (bookmark_urls_.empty()) {
    return;
  }
  OpenAllIfAllowed(
      base::to_address(browser_), bookmark_urls_.size(),
      base::BindOnce(
          [](BrowserWindowInterface* browser, std::vector<GURL> urls,
             mojom::ContainerPtr container) {
            for (const auto& url : urls) {
              brave::OpenUrlInContainer(browser, url, container);
            }
          },
          base::to_address(browser_), bookmark_urls_, container.Clone()));
}

void ContainersBookmarkMenuModelDelegate::OnNoContainerSelected() {
  CHECK(browser_);
  if (bookmark_urls_.empty()) {
    return;
  }
  OpenAllIfAllowed(
      base::to_address(browser_), bookmark_urls_.size(),
      base::BindOnce(
          [](BrowserWindowInterface* browser, std::vector<GURL> urls) {
            for (const auto& url : urls) {
              brave::OpenUrlWithoutContainer(browser, url);
            }
          },
          base::to_address(browser_), bookmark_urls_));
}

void ContainersBookmarkMenuModelDelegate::OnNewTemporaryContainerSelected() {
  CHECK(browser_);
  if (bookmark_urls_.empty()) {
    return;
  }
  OpenAllIfAllowed(base::to_address(browser_), bookmark_urls_.size(),
                   base::BindOnce(&brave::CreateTemporaryContainerAndOpenUrls,
                                  base::to_address(browser_), bookmark_urls_));
}

base::flat_set<std::string>
ContainersBookmarkMenuModelDelegate::GetCurrentContainerIds() {
  // The bookmark menu is not associated with any tab or link, so there are no
  // current container IDs.
  return {};
}

BrowserWindowInterface*
ContainersBookmarkMenuModelDelegate::GetBrowserToOpenSettings() {
  CHECK(browser_);
  return browser_;
}

float ContainersBookmarkMenuModelDelegate::GetScaleFactor() {
  if (!browser_) {
    CHECK_IS_TEST();
    return 1.0f;
  }
  auto* browser_view =
      BrowserView::GetBrowserViewForBrowser(base::to_address(browser_));
  if (!browser_view) {
    CHECK_IS_TEST();
    return 1.0f;
  }
  views::Widget* widget = browser_view->GetWidget();
  CHECK(widget);
  ui::Compositor* compositor = widget->GetCompositor();
  CHECK(compositor);
  return compositor->device_scale_factor();
}

}  // namespace containers

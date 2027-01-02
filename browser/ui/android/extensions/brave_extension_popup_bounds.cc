/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>

#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "extensions/browser/view_type_utils.h"
#include "extensions/common/mojom/view_type.mojom.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "ui/gfx/geometry/size.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "brave/browser/ui/android/extensions/jni_headers/BraveExtensionPopupBounds_jni.h"

namespace extensions {

namespace {

// Matches kMinSize in
// chrome/browser/ui/android/extensions/extension_action_popup_contents.cc.
constexpr int kMinSize = 25;

// A side panel fills whatever size it's given, so outside the phone sheet it
// starts at a fixed one until BraveSidePanelPopupFitter fits it: the width of
// SidePanelEntry::kSidePanelDefaultContentWidth and the height of kMaxSize in
// extension_action_popup_contents.cc.
constexpr gfx::Size kSidePanelSize = {400, 600};

// Auto-resize bounds and zoom of a popup shown in the phone popup sheet.
class ExtensionPopupBounds
    : public content::WebContentsUserData<ExtensionPopupBounds> {
 public:
  ~ExtensionPopupBounds() override = default;

  const gfx::Size& min_size() const { return min_size_; }
  const gfx::Size& max_size() const { return max_size_; }
  double zoom_factor() const { return zoom_factor_; }

  void SetSizes(const gfx::Size& min_size, const gfx::Size& max_size) {
    min_size_ = min_size;
    max_size_ = max_size;
  }
  void set_zoom_factor(double zoom_factor) { zoom_factor_ = zoom_factor; }

 private:
  friend WebContentsUserData;

  explicit ExtensionPopupBounds(content::WebContents* web_contents)
      : WebContentsUserData(*web_contents) {}

  gfx::Size min_size_;
  gfx::Size max_size_;
  double zoom_factor_ = 1.0;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(ExtensionPopupBounds);

}  // namespace

// Overrides upstream's auto-resize bounds and applies the zoom for popups shown
// in the phone sheet, and fixes the size of side panels shown elsewhere, e.g.
// in the tablet toolbar's popup. Called after upstream's
// ExtensionActionPopupContents::SetUpNewMainFrame() (plastered in by
// extension_action_popup_contents.cc.yaml in
// rewrite/chrome/browser/ui/android/extensions/), and when the sheet changes
// the bounds or zoom. A frame that isn't live yet has no view to resize; it
// gets them once SetUpNewMainFrame() runs for it.
void MaybeApplyBravePopupSheetBounds(
    content::RenderFrameHost* render_frame_host) {
  if (!render_frame_host->IsRenderFrameLive() ||
      !render_frame_host->GetView()) {
    return;
  }
  content::WebContents* const web_contents =
      content::WebContents::FromRenderFrameHost(render_frame_host);
  ExtensionPopupBounds* bounds =
      ExtensionPopupBounds::FromWebContents(web_contents);
  if (!bounds) {
    if (GetViewType(web_contents) == mojom::ViewType::kExtensionSidePanel) {
      render_frame_host->GetView()->EnableAutoResize(kSidePanelSize,
                                                     kSidePanelSize);
    }
    return;
  }
  render_frame_host->GetView()->EnableAutoResize(bounds->min_size(),
                                                 bounds->max_size());

  // Temporary, so it isn't saved for the extension's other pages. On top of the
  // default zoom, which follows Android's text scaling.
  content::HostZoomMap* zoom_map =
      content::HostZoomMap::GetForWebContents(web_contents);
  const content::GlobalRenderFrameHostId id = render_frame_host->GetGlobalId();
  if (bounds->zoom_factor() == 1.0 && !zoom_map->UsesTemporaryZoomLevel(id)) {
    return;
  }
  zoom_map->SetTemporaryZoomLevel(
      id, zoom_map->GetDefaultZoomLevel() +
              blink::ZoomFactorToZoomLevel(bounds->zoom_factor()));
}

static void JNI_BraveExtensionPopupBounds_Set(
    JNIEnv* env,
    content::WebContents* web_contents,
    int32_t min_width,
    int32_t max_width,
    int32_t min_height,
    int32_t max_height) {
  // Null once the native WebContents is gone, e.g. a re-layout after the
  // popup's contents were destroyed.
  if (!web_contents) {
    return;
  }
  // Unless the sheet makes the popup fill it, the small min sizes let the
  // popup report its own size, as on desktop.
  max_width = std::max(max_width, kMinSize);
  max_height = std::max(max_height, kMinSize);
  ExtensionPopupBounds::GetOrCreateForWebContents(web_contents)
      ->SetSizes(gfx::Size(std::clamp(min_width, kMinSize, max_width),
                           std::clamp(min_height, kMinSize, max_height)),
                 gfx::Size(max_width, max_height));

  // New main frames get the bounds when they're set up. The current one, e.g.
  // after a rotation, needs them applied here.
  MaybeApplyBravePopupSheetBounds(web_contents->GetPrimaryMainFrame());
}

static void JNI_BraveExtensionPopupBounds_SetZoomFactor(
    JNIEnv* env,
    content::WebContents* web_contents,
    double zoom_factor) {
  // Null once the native WebContents is gone.
  if (!web_contents) {
    return;
  }
  ExtensionPopupBounds::GetOrCreateForWebContents(web_contents)
      ->set_zoom_factor(zoom_factor);
  MaybeApplyBravePopupSheetBounds(web_contents->GetPrimaryMainFrame());
}

static bool JNI_BraveExtensionPopupBounds_IsSidePanel(
    JNIEnv* env,
    content::WebContents* web_contents) {
  return GetViewType(web_contents) == mojom::ViewType::kExtensionSidePanel;
}

}  // namespace extensions

DEFINE_JNI(BraveExtensionPopupBounds)

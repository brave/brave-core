/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>

#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/gfx/geometry/size.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "brave/browser/ui/android/extensions/jni_headers/BraveExtensionPopupBounds_jni.h"

namespace extensions {

namespace {

// Matches kMinSize in
// chrome/browser/ui/android/extensions/extension_action_popup_contents.cc.
constexpr int kMinHeight = 25;

// Auto-resize bounds of a popup shown in the phone popup sheet.
class ExtensionPopupBounds
    : public content::WebContentsUserData<ExtensionPopupBounds> {
 public:
  ~ExtensionPopupBounds() override = default;

  const gfx::Size& min_size() const { return min_size_; }
  const gfx::Size& max_size() const { return max_size_; }

  void SetSizes(const gfx::Size& min_size, const gfx::Size& max_size) {
    min_size_ = min_size;
    max_size_ = max_size;
  }

 private:
  friend WebContentsUserData;

  explicit ExtensionPopupBounds(content::WebContents* web_contents)
      : WebContentsUserData(*web_contents) {}

  gfx::Size min_size_;
  gfx::Size max_size_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(ExtensionPopupBounds);

}  // namespace

// Overrides upstream's auto-resize bounds for popups shown in the phone sheet,
// and is a no-op for other popups. Called after upstream's
// ExtensionActionPopupContents::SetUpNewMainFrame() (plastered in by
// extension_action_popup_contents.cc.yaml in
// rewrite/chrome/browser/ui/android/extensions/), and when the sheet changes
// the bounds. A frame that isn't live yet has no view to resize; it gets the
// bounds once SetUpNewMainFrame() runs for it.
void MaybeApplyBravePopupSheetBounds(
    content::RenderFrameHost* render_frame_host) {
  ExtensionPopupBounds* bounds = ExtensionPopupBounds::FromWebContents(
      content::WebContents::FromRenderFrameHost(render_frame_host));
  if (!bounds || !render_frame_host->IsRenderFrameLive() ||
      !render_frame_host->GetView()) {
    return;
  }
  render_frame_host->GetView()->EnableAutoResize(bounds->min_size(),
                                                 bounds->max_size());
}

static void JNI_BraveExtensionPopupBounds_Set(
    JNIEnv* env,
    content::WebContents* web_contents,
    int32_t width,
    int32_t max_height) {
  // Null once the native WebContents is gone, e.g. a re-layout after the
  // popup's contents were destroyed.
  if (!web_contents) {
    return;
  }
  ExtensionPopupBounds::GetOrCreateForWebContents(web_contents)
      ->SetSizes(gfx::Size(width, kMinHeight),
                 gfx::Size(width, std::max(max_height, kMinHeight)));

  // New main frames get the bounds when they're set up. The current one, e.g.
  // after a rotation, needs them applied here.
  MaybeApplyBravePopupSheetBounds(web_contents->GetPrimaryMainFrame());
}

}  // namespace extensions

DEFINE_JNI(BraveExtensionPopupBounds)

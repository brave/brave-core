/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/safe_builtins/renderer/safe_builtins_render_frame_observer.h"

#include "brave/components/safe_builtins/renderer/safe_builtins_helpers.h"
#include "content/public/common/isolated_world_ids.h"

namespace brave {

SafeBuiltinsRenderFrameObserver::SafeBuiltinsRenderFrameObserver(
    content::RenderFrame* render_frame,
    base::SelfDeletingPassKey key)
    : content::RenderFrameObserver(render_frame), base::SelfDeleting(key) {}

SafeBuiltinsRenderFrameObserver::~SafeBuiltinsRenderFrameObserver() = default;

void SafeBuiltinsRenderFrameObserver::DidCreateScriptContext(
    v8::Local<v8::Context> context,
    int32_t world_id) {
  if (world_id == content::ISOLATED_WORLD_ID_GLOBAL) {
    PrepareSafeBuiltins(context);
  }
}

void SafeBuiltinsRenderFrameObserver::OnDestruct() {
  delete this;
}

}  // namespace brave

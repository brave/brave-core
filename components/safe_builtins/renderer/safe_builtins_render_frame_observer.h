/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_SAFE_BUILTINS_RENDERER_SAFE_BUILTINS_RENDER_FRAME_OBSERVER_H_
#define BRAVE_COMPONENTS_SAFE_BUILTINS_RENDERER_SAFE_BUILTINS_RENDER_FRAME_OBSERVER_H_

#include <stdint.h>

#include "base/memory/self_deleting.h"
#include "content/public/renderer/render_frame_observer.h"
#include "v8/include/v8-forward.h"

namespace brave {

// Captures the safe builtins for every main world context as it is created,
// before page script can run in it.
class SafeBuiltinsRenderFrameObserver : public content::RenderFrameObserver,
                                        public base::SelfDeleting {
 public:
  SafeBuiltinsRenderFrameObserver(content::RenderFrame* render_frame,
                                  base::SelfDeletingPassKey key);
  SafeBuiltinsRenderFrameObserver(const SafeBuiltinsRenderFrameObserver&) =
      delete;
  SafeBuiltinsRenderFrameObserver& operator=(
      const SafeBuiltinsRenderFrameObserver&) = delete;

 private:
  ~SafeBuiltinsRenderFrameObserver() override;

  // content::RenderFrameObserver:
  void DidCreateScriptContext(v8::Local<v8::Context> context,
                              int32_t world_id) override;
  void OnDestruct() override;
};

}  // namespace brave

#endif  // BRAVE_COMPONENTS_SAFE_BUILTINS_RENDERER_SAFE_BUILTINS_RENDER_FRAME_OBSERVER_H_

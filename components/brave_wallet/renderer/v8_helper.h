/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_RENDERER_V8_HELPER_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_RENDERER_V8_HELPER_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "content/public/renderer/render_frame_observer.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-exception.h"
#include "v8/include/v8-isolate.h"
#include "v8/include/v8-local-handle.h"
#include "v8/include/v8-value.h"

namespace blink {
class WebLocalFrame;
}  // namespace blink

namespace brave_wallet {

// Providers are installed without page script (see ScopedDisallowPageScript),
// but if anything removes the frame meanwhile its RenderFrame is destroyed.
// Pass GetWeakPtr() instead of a raw RenderFrame*, and null-check it right
// before each dereference. The WeakPtrs are only valid while this observer is
// alive.
class RenderFrameLifetimeObserver : public content::RenderFrameObserver {
 public:
  explicit RenderFrameLifetimeObserver(content::RenderFrame* render_frame);
  ~RenderFrameLifetimeObserver() override;

  // Null once the RenderFrame starts being destroyed.
  base::WeakPtr<content::RenderFrame> GetWeakPtr();

 private:
  // content::RenderFrameObserver:
  // Doesn't delete |this|: the creator owns it.
  void OnDestruct() override;

  base::WeakPtrFactory<content::RenderFrame> weak_ptr_factory_;
};

// While alive, V8 throws instead of running JS, so the page's accessors and
// Proxy traps can't run (and remove the frame) during a property operation on
// a page-facing object. The operation just fails; the exception is dropped on
// destruction. Don't touch our own gin accessors (e.g. `version`) in the scope:
// they are API functions, which are blocked too.
class ScopedDisallowPageScript {
 public:
  explicit ScopedDisallowPageScript(v8::Isolate* isolate);
  ~ScopedDisallowPageScript();

  ScopedDisallowPageScript(const ScopedDisallowPageScript&) = delete;
  ScopedDisallowPageScript& operator=(const ScopedDisallowPageScript&) = delete;

 private:
  v8::Isolate::DisallowJavascriptExecutionScope no_script_;
  v8::TryCatch try_catch_;
};

v8::MaybeLocal<v8::Value> GetProperty(v8::Local<v8::Context> context,
                                      v8::Local<v8::Value> object,
                                      std::string_view name);
v8::Maybe<bool> CreateDataProperty(v8::Local<v8::Context> context,
                                   v8::Local<v8::Object> object,
                                   std::string_view name,
                                   v8::Local<v8::Value> value);

v8::MaybeLocal<v8::Value> CallMethodOfObject(
    blink::WebLocalFrame* web_frame,
    std::string_view object_name,
    std::string_view method_name,
    std::vector<v8::Local<v8::Value>>&& args);

v8::MaybeLocal<v8::Value> CallMethodOfObject(
    blink::WebLocalFrame* web_frame,
    v8::Local<v8::Value> object,
    std::string_view method_name,
    std::vector<v8::Local<v8::Value>>&& args);

v8::MaybeLocal<v8::Value> ExecuteScript(blink::WebLocalFrame* web_frame,
                                        const std::string& script);

// Returns an empty value without running the script if the frame is gone.
v8::MaybeLocal<v8::Value> ExecuteScript(
    const base::WeakPtr<content::RenderFrame>& weak_render_frame,
    const std::string& script);

// By default we allow extensions to overwrite the window.[provider] object
// but if the user goes into settings and explicitly selects to use Brave Wallet
// then we will block modifications to window.[provider] here.
// A failed define is ignored: |global| can be a page-controlled object whose
// Proxy trap throws.
void SetProviderNonWritable(v8::Local<v8::Context> context,
                            v8::Local<v8::Object> global,
                            v8::Local<v8::Value> provider_obj,
                            v8::Local<v8::String> provider_name,
                            bool is_enumerable);

void SetOwnPropertyWritable(v8::Local<v8::Context> context,
                            v8::Local<v8::Object> provider_object,
                            v8::Local<v8::String> property_name,
                            bool writable);

// Defines the property with `name` to be enumerable but non-configurable on the
// target object, `object`. If the property does not exist, this function does
// nothing.
void SealOwnProperty(v8::Local<v8::Context> context,
                     v8::Local<v8::Object> object,
                     v8::Local<v8::String> name);

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_RENDERER_V8_HELPER_H_

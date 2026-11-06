// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_search/brave_search_make_default_javascript_feature.h"

#include <optional>
#include <string>

#include "base/containers/fixed_flat_set.h"
#include "base/numerics/safe_conversions.h"
#include "base/values.h"
#include "brave/ios/browser/brave_search/brave_search_make_default_tab_helper.h"
#include "ios/web/public/js_messaging/script_message.h"
#include "ios/web/public/js_messaging/script_message_dict_value.h"
#include "ios/web/public/js_messaging/script_message_value.h"
#include "ios/web/public/web_state.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace {

constexpr char kScriptName[] = "brave_search_make_default_helper";
constexpr char kScriptHandlerName[] = "BraveSearchMakeDefaultMessageHandler";
constexpr char kMethodIdKey[] = "method_id";
constexpr int kMethodGetCanSetDefault = 1;
constexpr int kMethodSetDefault = 2;

}  // namespace

BraveSearchMakeDefaultJavaScriptFeature::
    BraveSearchMakeDefaultJavaScriptFeature()
    : JavaScriptFeature(
          web::ContentWorld::kPageContentWorld,
          {FeatureScript::CreateWithFilename(
              kScriptName,
              FeatureScript::InjectionTime::kDocumentStart,
              FeatureScript::TargetFrames::kMainFrame,
              FeatureScript::ReinjectionBehavior::kInjectOncePerWindow,
              FeatureScript::PlaceholderReplacementsCallback(),
              web::OriginFilter::kBraveSearch)},
          /*dependent_features=*/{},
          web::OriginFilter::kBraveSearch) {}

BraveSearchMakeDefaultJavaScriptFeature::
    ~BraveSearchMakeDefaultJavaScriptFeature() = default;

// static
BraveSearchMakeDefaultJavaScriptFeature*
BraveSearchMakeDefaultJavaScriptFeature::GetInstance() {
  static base::NoDestructor<BraveSearchMakeDefaultJavaScriptFeature> instance;
  return instance.get();
}

bool BraveSearchMakeDefaultJavaScriptFeature::GetFeatureRepliesToMessages()
    const {
  return true;
}

std::optional<std::string>
BraveSearchMakeDefaultJavaScriptFeature::GetScriptMessageHandlerName() const {
  return kScriptHandlerName;
}

void BraveSearchMakeDefaultJavaScriptFeature::ScriptMessageReceivedWithReply(
    web::WebState* web_state,
    const web::ScriptMessage& message,
    ScriptMessageReplyCallback callback) {
  if (!message.is_main_frame()) {
    std::move(callback).Run(nullptr, nil);
    return;
  }

  if (message.body().type() != base::Value::Type::DICT) {
    std::move(callback).Run(nullptr, nil);
    return;
  }
  const web::ScriptMessageDictValue& body = message.body().GetDict();

  std::optional<int> method_id = body.FindInt(kMethodIdKey);
  if (!method_id) {
    std::move(callback).Run(nullptr, nil);
    return;
  }

  BraveSearchMakeDefaultTabHelper* tab_helper =
      BraveSearchMakeDefaultTabHelper::FromWebState(web_state);
  if (!tab_helper) {
    std::move(callback).Run(nullptr, nil);
    return;
  }

  switch (*method_id) {
    case kMethodGetCanSetDefault: {
      const base::Value reply(tab_helper->GetCanSetDefaultSearchProvider());
      std::move(callback).Run(&reply, nil);
      return;
    }
    case kMethodSetDefault:
      tab_helper->SetIsDefaultSearchProvider();
      std::move(callback).Run(nullptr, nil);
      return;
    default:
      std::move(callback).Run(nullptr, nil);
  }
}

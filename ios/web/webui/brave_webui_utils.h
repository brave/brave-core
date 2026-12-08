// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_WEB_WEBUI_BRAVE_WEBUI_UTILS_H_
#define BRAVE_IOS_WEB_WEBUI_BRAVE_WEBUI_UTILS_H_

#include <string>

#include "base/containers/span.h"
#include "build/build_config.h"

class BraveWebUIIOSDataSource;

namespace web {
class WebUIIOS;
}  // namespace web

namespace webui {
struct ResourcePath;
}  // namespace webui

namespace brave {

// Add brave resource path mapping and localized strings to new data source.
// `replace_i18n_in_js` false leaves JS untouched, e.g. wasm-bindgen glue
// that i18n replacement could corrupt.
BraveWebUIIOSDataSource* CreateAndAddWebUIDataSource(
    web::WebUIIOS* web_ui,
    std::string_view name,
    base::span<const webui::ResourcePath> resource_paths,
    int html_resource_id,
    bool replace_i18n_in_js = true);

}  // namespace brave

#endif  // BRAVE_IOS_WEB_WEBUI_BRAVE_WEBUI_UTILS_H_

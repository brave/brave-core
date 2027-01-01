/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"

namespace {

void SetSanitizedImageLoaderOptions(network::SimpleURLLoader* loader) {
  loader->SetURLLoaderFactoryOptions(
      network::mojom::kURLLoadOptionBlockLocalRequest);
}

}  // namespace

#include <chrome/browser/ui/webui/sanitized_image/sanitized_image_source.cc>

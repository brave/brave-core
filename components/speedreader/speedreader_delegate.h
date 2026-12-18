/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_SPEEDREADER_SPEEDREADER_DELEGATE_H_
#define BRAVE_COMPONENTS_SPEEDREADER_SPEEDREADER_DELEGATE_H_

#include <cstdint>
#include <string>

class GURL;

namespace speedreader {

enum class DistillationResult : int;

// SpeedreaderDelegate is an interface for the speedreader component to
// notify a tab_helper.
class SpeedreaderDelegate {
 public:
  virtual bool IsPageDistillationAllowed() = 0;
  // Whether the stored page content is for the navigation |navigation_id|
  // loading |url|.
  virtual bool IsPageContentFor(int64_t navigation_id, const GURL& url) = 0;
  virtual std::string TakePageContent() = 0;
  virtual void OnDistillComplete(DistillationResult result) = 0;
  virtual void OnDistilledDocumentSent() = 0;

 protected:
  virtual ~SpeedreaderDelegate() = default;
};

}  // namespace speedreader

#endif  // BRAVE_COMPONENTS_SPEEDREADER_SPEEDREADER_DELEGATE_H_

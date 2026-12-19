// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/browser/actor/execution_engine.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "components/actor/core/journal_details_builder.h"
#include "extensions/buildflags/buildflags.h"
#include "url/gurl.h"
#if BUILDFLAG(ENABLE_EXTENSIONS)
#include "extensions/common/extension_urls.h"
#endif

namespace {

bool IsChromeWebStoreURL(const GURL& url) {
#if BUILDFLAG(ENABLE_EXTENSIONS)
  return (url.GetHost() == extension_urls::GetWebstoreLaunchURL().GetHost()) ||
         (url.GetHost() == extension_urls::GetNewWebstoreLaunchURL().GetHost());
#else
  return false;
#endif
}

// Whether the actor must not act on `url` because it is an extension store
// URL, whatever the origin gating checker decides. Logs the decision if so.
bool IsExtensionStoreUrlBlocked(actor::AggregatedJournal& journal,
                                actor::TaskId task_id,
                                const GURL& url) {
  if (!IsChromeWebStoreURL(url)) {
    return false;
  }
  journal.Log(
      url, task_id, "OriginGatingDecision",
      actor::JournalDetailsBuilder().AddError("Extension store URL").Build());
  return true;
}

// Blocks a page action on an extension store URL: runs `callback` with the
// result code asynchronously and returns true. Does nothing otherwise.
bool BlockExtensionStorePageAction(
    actor::AggregatedJournal& journal,
    actor::TaskId task_id,
    const GURL& url,
    base::OnceCallback<void(actor::mojom::ActionResultCode)> callback) {
  if (!IsExtensionStoreUrlBlocked(journal, task_id, url)) {
    return false;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(std::move(callback),
                     actor::BlockReasonToResultCode(
                         actor::MayActOnUrlBlockReason::kBlockedByStaticList,
                         /*for_navigation=*/false)));
  return true;
}

// Blocks a navigation to an extension store URL: runs `callback` with the
// block reason asynchronously and returns true. Does nothing otherwise, and
// leaves `callback` untouched.
bool BlockExtensionStoreNavigation(
    actor::AggregatedJournal& journal,
    actor::TaskId task_id,
    const GURL& url,
    actor::DecisionCallbackWithReason& callback) {
  if (!IsExtensionStoreUrlBlocked(journal, task_id, url)) {
    return false;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(std::move(callback),
                     actor::MayActOnUrlBlockReason::kBlockedByStaticList));
  return true;
}

}  // namespace

#include <chrome/browser/actor/execution_engine.cc>

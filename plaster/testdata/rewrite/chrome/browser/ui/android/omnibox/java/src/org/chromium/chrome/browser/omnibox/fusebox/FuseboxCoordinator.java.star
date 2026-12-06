# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "FuseboxCoordinator",
    # Do not update Fusebox's default-search-engine state when
    # TemplateUrlService has no native object.
    #
    # Android can recreate an activity while this Java object remains after
    # native code clears its pointer. Return before calling JNI.
    java.method("onTemplateURLServiceChanged", prepend = """if (!mTemplateUrlService.hasNativeService()) {
    return;
}"""),
)

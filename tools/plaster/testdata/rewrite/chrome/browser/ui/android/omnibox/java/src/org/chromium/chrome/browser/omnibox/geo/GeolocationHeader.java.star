# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "GeolocationHeader",
    # Guard default search engine geolocation after native teardown.
    #
    # Android can recreate an activity while this Java object remains after
    # native code clears its pointer. Do not calculate the location header for the
    # default search engine when TemplateUrlService has no native object. Return
    # UNSUITABLE_URL before calling JNI methods such as getUrlForSearchQuery.
    java.method("geoHeaderStateForDse", prepend = """if (!templateService.hasNativeService()) {
    return HeaderState.UNSUITABLE_URL;
}"""),
    java.method(
        "geoHeaderStateForUrl",
        # Guard URL geolocation after TemplateUrlService native teardown.
        #
        # Omnibox URL loads use getGeoHeader, which reaches this path without going
        # through geoHeaderStateForDse. The Java TemplateUrlService can outlive
        # native teardown during activity recreation. Do not call TemplateUrlService
        # JNI from geoHeaderStateForUrl when the native object is gone.
        java.condition(
            "profile == null || service == null",
            insert_after = "if (!service.hasNativeService()) return HeaderState.UNSUITABLE_URL;",
        ),
    ),
)

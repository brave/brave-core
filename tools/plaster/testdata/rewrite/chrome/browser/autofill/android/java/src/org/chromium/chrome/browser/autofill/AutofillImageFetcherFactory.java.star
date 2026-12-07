# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Import the image fetcher factory for the fallback fetcher.
java.imports(add = [
    "org.chromium.components.image_fetcher.ImageFetcherConfig",
    "org.chromium.components.image_fetcher.ImageFetcherFactory",
])

java.type(
    "AutofillImageFetcherFactory",
    java.method(
        "getForProfile",
        # The native AutofillImageFetcher is disabled. Upstream UI expects a
        # non-null fetcher, so hand out a cache-only one. Prefetches only come
        # from native, so it never fetches anything.
        java.statement("return AutofillImageFetcherFactoryJni.get().getForProfile(profile);", replace = """if (sBraveFetcher == null) {
    sBraveFetcher =
            new AutofillImageFetcher(
                    ImageFetcherFactory.createImageFetcher(
                            ImageFetcherConfig.DISK_CACHE_ONLY,
                            profile.getOriginalProfile().getProfileKey()));
}
return sBraveFetcher;"""),
    ),
    # Hold the cache-only fetcher.
    java.field(
        "sAutofillImageFetcherForTesting",
        insert_after = "private @Nullable static AutofillImageFetcher sBraveFetcher;",
    ),
)

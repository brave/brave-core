# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.namespace(
    "content",
    cxx.namespace(
        cxx.ANONYMOUS,
        cxx.function(
            "MatchesStorageKey",
            # Add a kThirdPartiesOnly case to the first (per-origin) switch in
            # MatchesStorageKey.
            #
            # kThirdPartiesOnly restricts cleanup to third-party storage keys only,
            # matching by origin rather than by registrable domain.
            cxx.switch(
                "match_mode",
                add_case = snippet("""
                    case BrowsingDataFilterBuilder::OriginMatchingMode::kThirdPartiesOnly:
                      if (storage_key.IsThirdPartyContext() &&
                          storage_key.MatchesOriginForTrustedStorageDeletion(origin)) {
                        return is_delete_list;
                      }
                      break;
                """),
                nth = 1,
            ),
            # Add a kThirdPartiesOnly case to the second (registrable-domain) switch
            # in MatchesStorageKey.
            #
            # Same as the per-origin case above, but matching by registrable domain.
            cxx.switch(
                "match_mode",
                add_case = snippet("""
                    case OriginMatchingMode::kThirdPartiesOnly:
                      return is_delete_list ==
                             std::ranges::any_of(registerable_domains, [&](const std::string&
                                                                               domain) {
                               return storage_key.IsThirdPartyContext() &&
                                      storage_key
                                          .MatchesRegistrableDomainForTrustedStorageDeletion(
                                              domain);
                             });
                """),
                nth = 2,
            ),
        ),
    ),
)

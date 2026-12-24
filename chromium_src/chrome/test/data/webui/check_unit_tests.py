# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import dataclasses

import override_utils

_OVERRIDDEN_SUFFIX = '-chromium'


def _upstream_stem(stem):
    if stem.endswith(_OVERRIDDEN_SUFFIX):
        return stem[: -len(_OVERRIDDEN_SUFFIX)]
    return stem


# A `chromium_src` override of a WebUI element renames the upstream file to
# `<name>-chromium.ts`, so look its tests and exclusions up by `<name>`.
@override_utils.override_function(globals())
def _collect_required_units(original_function, manifest_paths):
    required, errors = original_function(manifest_paths)
    remapped = []
    for unit in required:
        rel_stem = _upstream_stem(unit.rel_stem)
        remapped.append(
            dataclasses.replace(
                unit,
                rel_ts=f'{rel_stem}.ts',
                rel_stem=rel_stem,
                basename_stem=_upstream_stem(unit.basename_stem),
            )
        )
    return sorted(remapped, key=lambda u: u.rel_ts), errors

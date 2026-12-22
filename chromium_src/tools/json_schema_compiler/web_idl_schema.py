# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import override_utils


# Upstream doesn't know the Brave-only [none_as_absent_optional] attribute. Map
# it to the compiler option that Brave's cc_generator.py patch reads, as the
# idl_schema.py patch does for .idl schemas.
@override_utils.override_method(Namespace)
def process(self, original_method):
    result = original_method(self)
    if HasExtendedAttribute(self.namespace, 'none_as_absent_optional'):
        result['compiler_options']['none_as_absent_optional'] = True
    return result

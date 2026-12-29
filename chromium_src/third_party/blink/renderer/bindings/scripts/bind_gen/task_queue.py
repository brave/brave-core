# Copyright (c) 2025 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import sys

# Fail loudly on every platform if upstream renames or removes the cap.
assert hasattr(TaskQueue, '_MAX_WORKERS')  # pylint: disable=undefined-variable

# Ensure python on MacOS does not hang because of big multiprocessing pool.
# https://github.com/brave/brave-browser/issues/22692
if sys.platform == 'darwin':
    TaskQueue._MAX_WORKERS = 4  # pylint: disable=undefined-variable

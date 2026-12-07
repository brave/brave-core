# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Leave the mDNS API schema out on mobile Android, matching the
# //chrome/browser/extensions/api/mdns dependency.
gn.condition("enable_service_discovery", add_and = "(!is_android || is_desktop_android)")

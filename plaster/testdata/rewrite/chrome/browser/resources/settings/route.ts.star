# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Import Brave's routes so the Brave sections can be added to the router.
ts.imports(add = "import addBraveRoutes from './brave_routes.js'")

ts.function(
    "createRoutes",
    # Wire Brave's routes into the router `createRoutes()` builds.
    ts.statement("return r as unknown as SettingsRoutes;", insert_before = "addBraveRoutes(r);"),
)

ts.function(
    "getTopLevelRoute",
    # Make Brave's get-started route the top level route for non-guests.
    #
    # Brave has no People section; its profile and import routes live under
    # `GET_STARTED`.
    re.match(re.pattern(r"routes\.PEOPLE;"), replace = "routes.GET_STARTED;"),
)

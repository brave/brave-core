# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Add a document-change callback.
#
# This callback is used to reset playback state from the previous document.
java.type("MediaSessionObserver", prepend = """/** Called only when a new document commits in the primary main frame. */
public void mediaSessionDocumentChanged() {}""")

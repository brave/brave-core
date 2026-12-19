// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'

const isDocumentVisible = () => document.visibilityState === 'visible'

// Whether the page is visible, e.g. not in a background tab.
export default function useIsDocumentVisible() {
  const [isVisible, setIsVisible] = React.useState(isDocumentVisible)

  React.useEffect(() => {
    const update = () => setIsVisible(isDocumentVisible())
    update()
    document.addEventListener('visibilitychange', update)
    return () => document.removeEventListener('visibilitychange', update)
  }, [])

  return isVisible
}

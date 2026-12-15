// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { Redirect, Route, Switch } from 'react-router'

// Types
import { WalletRoutes } from '$wallet/constants/types'

// Components
import {
  WalletPageStory, //
} from '$wallet/stories/wrappers/wallet-page-story-wrapper'
import { OnboardingSelectWalletDevice } from './onboarding_select_hardware_wallet_device'

// The screen reads the account type from the route and redirects when it is
// missing, which leaves the story blank.
const ethereumDeviceRoute =
  WalletRoutes.OnboardingHardwareWalletConnectSelectDevice.replace(
    ':accountTypeName?',
    'ethereum',
  )

export const OnboardingSelectWalletDeviceStory = {
  render: () => {
    return (
      <WalletPageStory>
        <Switch>
          <Route
            path={WalletRoutes.OnboardingHardwareWalletConnectSelectDevice}
          >
            <OnboardingSelectWalletDevice />
          </Route>
          <Redirect to={ethereumDeviceRoute} />
        </Switch>
      </WalletPageStory>
    )
  },
}

export default {
  title: 'Wallet/Desktop/Screens/OnboardingV2',
  component: OnboardingSelectWalletDevice,
}

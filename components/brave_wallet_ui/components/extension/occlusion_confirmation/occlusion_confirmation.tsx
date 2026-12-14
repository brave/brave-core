// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Button from '@brave/nala/react/button'
import ProgressRing from '@brave/nala/react/progressRing'
import Tooltip from '@brave/nala/react/tooltip'

// Utils
import { getLocale } from '../../../../common/locale'
import { OCCLUSION_GRACE_PERIOD_MS } from '../../../common/constants/magics'

// Hooks
import { useAppDispatch } from '../../../common/hooks/use-redux'
import { useSafePanelSelector } from '../../../common/hooks/use-safe-selector'

// Actions & Selectors
import { PanelActions } from '../../../panel/actions'
import { PanelSelectors } from '../../../panel/selectors'

// Components
import { PanelWrapper } from '../../../panel/panel_wrapper/panel_wrapper'

// Style
import {
  Wrapper,
  Background,
  Overlay,
  Header,
  Content,
  IconTile,
  WarningIcon,
  TextGroup,
  Title,
  Description,
  Footer,
  Explanation,
} from './occlusion_confirmation.style'
import { FullScreenWrapper } from '../../../page/screens/page-screen.styles'

/**
 * Whether the user can continue: the panel is not covered, and has not been
 * for `OCCLUSION_GRACE_PERIOD_MS`. Updates itself when that time has passed.
 */
function useCanContinue() {
  const occluded = useSafePanelSelector(PanelSelectors.occluded)
  const uncoveredAt = useSafePanelSelector(PanelSelectors.occlusionUncoveredAt)

  // The time the grace period is judged against. It only moves when the grace
  // period may have ended, so it is never ahead of when that is known.
  const [now, setNow] = React.useState(() => performance.now())

  const canContinueAt =
    occluded === false && uncoveredAt !== undefined
      ? uncoveredAt + OCCLUSION_GRACE_PERIOD_MS
      : undefined

  React.useEffect(() => {
    if (canContinueAt === undefined || now >= canContinueAt) {
      return
    }
    // A timer can fire a little early. That leaves `now` short of the end, and
    // this effect runs again for the rest.
    const timer = setTimeout(
      () => setNow(performance.now()),
      Math.max(canContinueAt - performance.now(), 0),
    )
    return () => clearTimeout(timer)
  }, [canContinueAt, now])

  return (
    occluded === false && (canContinueAt === undefined || now >= canContinueAt)
  )
}

/** Asks the user to continue. It sits on top of the screen that was covered. */
export const OcclusionConfirmation = () => {
  const dispatch = useAppDispatch()
  const canContinue = useCanContinue()

  // The disabled button is for the user. This is what holds if a press gets
  // through anyway: the slice checks the same rule before it lets go.
  const onShowWallet = React.useCallback(() => {
    dispatch(PanelActions.acknowledgeOcclusion())
  }, [dispatch])

  return (
    <Overlay>
      <Header textColor='primary'>{getLocale(S.BRAVE_WALLET_WARNING)}</Header>
      <Content>
        <IconTile>
          <WarningIcon />
        </IconTile>
        <TextGroup>
          <Title textColor='primary'>
            {getLocale(S.BRAVE_WALLET_PANEL_COVERED_TITLE)}
          </Title>
          <Description textColor='primary'>
            {getLocale(S.BRAVE_WALLET_PANEL_COVERED_DESCRIPTION)}
          </Description>
        </TextGroup>
        {/* Opens on hover and on focus, so it works with a keyboard. */}
        <Tooltip
          mode='default'
          placement='top'
        >
          <Button
            kind='plain'
            size='small'
          >
            {getLocale(S.BRAVE_WALLET_PANEL_COVERED_WHY_BUTTON)}
          </Button>
          <Explanation slot='content'>
            {getLocale(S.BRAVE_WALLET_PANEL_COVERED_WHY_EXPLANATION)}
          </Explanation>
        </Tooltip>
      </Content>
      <Footer>
        <Button
          kind='filled'
          size='medium'
          isDisabled={!canContinue}
          onClick={onShowWallet}
        >
          {getLocale(S.BRAVE_WALLET_PANEL_COVERED_SHOW_WALLET_BUTTON)}
        </Button>
      </Footer>
    </Overlay>
  )
}

interface OcclusionGateProps {
  children: React.ReactNode
}

/**
 * Shows `children` only while the browser has not seen another window cover
 * the panel. Once it has, `children` stay on screen blurred and unusable behind
 * a screen that asks the user to continue, so a screen the user may not have
 * been able to see is never one they can answer.
 *
 * `children` keep their place in the tree either way, so covering the panel and
 * continuing do not remount them and what the user had entered is kept.
 */
export const OcclusionGate = ({ children }: OcclusionGateProps) => {
  const occlusionDetected = useSafePanelSelector(
    PanelSelectors.occlusionDetected,
  )

  // The browser has not said yet. Rendering `children` now would defeat the
  // point of waiting for it.
  if (occlusionDetected === undefined) {
    return (
      <PanelWrapper>
        <FullScreenWrapper>
          <ProgressRing mode='indeterminate' />
        </FullScreenWrapper>
      </PanelWrapper>
    )
  }

  return (
    <Wrapper $covered={occlusionDetected}>
      {/* `inert` keeps the covered screen out of reach of the mouse, the
          keyboard and assistive technology. */}
      <Background
        $covered={occlusionDetected}
        inert={occlusionDetected}
        aria-hidden={occlusionDetected || undefined}
      >
        {children}
      </Background>
      {occlusionDetected && <OcclusionConfirmation />}
    </Wrapper>
  )
}

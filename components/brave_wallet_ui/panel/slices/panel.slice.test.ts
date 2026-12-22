// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import type { AnyAction } from '@reduxjs/toolkit'

import { PanelState } from '../../constants/types'
import { OCCLUSION_GRACE_PERIOD_MS } from '../../common/constants/magics'
import { mockPanelState } from '../../stories/mock-data/mock-panel-state'
import { createPanelSlice } from './panel.slice'

describe('panel slice occlusion', () => {
  const slice = createPanelSlice(mockPanelState)
  const { occlusionChanged, acknowledgeOcclusion } = slice.actions

  let nowMs = 0

  // Reduces the action `makeAction` creates with the clock at `at`. The clock
  // is read when the action is created.
  function reduce(
    state: PanelState,
    at: number,
    makeAction: () => AnyAction,
  ): PanelState {
    nowMs = at
    return slice.reducer(state, makeAction())
  }

  beforeEach(() => {
    nowMs = 0
    jest.spyOn(performance, 'now').mockImplementation(() => nowMs)
  })

  afterEach(() => {
    jest.restoreAllMocks()
  })

  it('knows nothing until the browser has said', () => {
    expect(mockPanelState.occluded).toBeUndefined()
    expect(mockPanelState.occlusionDetected).toBeUndefined()
  })

  it('takes the state the browser reports first', () => {
    expect(
      reduce(mockPanelState, 0, () => occlusionChanged(false)),
    ).toMatchObject({ occluded: false, occlusionDetected: false })
    expect(
      reduce(mockPanelState, 0, () => occlusionChanged(true)),
    ).toMatchObject({ occluded: true, occlusionDetected: true })
  })

  it('remembers a covering that is uncovered right after it is reported', () => {
    let state = reduce(mockPanelState, 10, () => occlusionChanged(true))
    state = reduce(state, 20, () => occlusionChanged(false))

    expect(state).toMatchObject({
      occluded: false,
      occlusionDetected: true,
      occlusionUncoveredAt: 20,
    })
  })

  it('remembers that the panel was covered after it is uncovered', () => {
    let state = reduce(mockPanelState, 0, () => occlusionChanged(false))
    state = reduce(state, 100, () => occlusionChanged(true))
    expect(state).toMatchObject({ occluded: true, occlusionDetected: true })
    expect(state.occlusionUncoveredAt).toBeUndefined()

    state = reduce(state, 300, () => occlusionChanged(false))
    expect(state).toMatchObject({
      occluded: false,
      occlusionDetected: true,
      occlusionUncoveredAt: 300,
    })
  })

  it('does not treat an uncovered panel that was never covered as covered', () => {
    const state = reduce(mockPanelState, 5, () => occlusionChanged(false))

    expect(state).toMatchObject({ occluded: false, occlusionDetected: false })
    expect(state.occlusionUncoveredAt).toBeUndefined()
  })

  it('cannot continue while the panel is covered', () => {
    let state = reduce(mockPanelState, 0, () => occlusionChanged(true))
    state = reduce(state, 10_000, () => acknowledgeOcclusion())

    expect(state.occlusionDetected).toBe(true)
  })

  it('cannot continue until the grace period has passed', () => {
    let state = reduce(mockPanelState, 0, () => occlusionChanged(true))
    state = reduce(state, 1000, () => occlusionChanged(false))

    state = reduce(state, 1000, () => acknowledgeOcclusion())
    expect(state.occlusionDetected).toBe(true)

    state = reduce(state, 1000 + OCCLUSION_GRACE_PERIOD_MS - 1, () =>
      acknowledgeOcclusion(),
    )
    expect(state.occlusionDetected).toBe(true)

    state = reduce(state, 1000 + OCCLUSION_GRACE_PERIOD_MS, () =>
      acknowledgeOcclusion(),
    )
    expect(state.occlusionDetected).toBe(false)
  })

  it('cannot continue when covered again before the grace period ended', () => {
    let state = reduce(mockPanelState, 0, () => occlusionChanged(true))
    state = reduce(state, 100, () => occlusionChanged(false))
    // Covered again while the grace period of the first uncovering runs.
    state = reduce(state, 400, () => occlusionChanged(true))
    expect(state.occlusionUncoveredAt).toBeUndefined()

    // That grace period is over by now, but the panel is covered.
    state = reduce(state, 100 + OCCLUSION_GRACE_PERIOD_MS + 1, () =>
      acknowledgeOcclusion(),
    )
    expect(state.occlusionDetected).toBe(true)
  })

  it('starts the grace period again when covered again', () => {
    let state = reduce(mockPanelState, 0, () => occlusionChanged(true))
    state = reduce(state, 100, () => occlusionChanged(false))
    state = reduce(state, 400, () => occlusionChanged(true))
    state = reduce(state, 450, () => occlusionChanged(false))

    // The grace period of the first uncovering is over, the second one is not.
    state = reduce(state, 100 + OCCLUSION_GRACE_PERIOD_MS, () =>
      acknowledgeOcclusion(),
    )
    expect(state.occlusionDetected).toBe(true)

    state = reduce(state, 450 + OCCLUSION_GRACE_PERIOD_MS - 1, () =>
      acknowledgeOcclusion(),
    )
    expect(state.occlusionDetected).toBe(true)

    state = reduce(state, 450 + OCCLUSION_GRACE_PERIOD_MS, () =>
      acknowledgeOcclusion(),
    )
    expect(state.occlusionDetected).toBe(false)
  })

  it('remembers a later covering after continuing', () => {
    let state = reduce(mockPanelState, 0, () => occlusionChanged(true))
    state = reduce(state, 10, () => occlusionChanged(false))
    state = reduce(state, 10 + OCCLUSION_GRACE_PERIOD_MS, () =>
      acknowledgeOcclusion(),
    )
    expect(state.occlusionDetected).toBe(false)

    state = reduce(state, 2000, () => occlusionChanged(true))
    expect(state.occlusionDetected).toBe(true)
  })

  it('has nothing to continue from when it was not covered', () => {
    let state = reduce(mockPanelState, 0, () => occlusionChanged(false))
    state = reduce(state, 10, () => acknowledgeOcclusion())

    expect(state.occlusionDetected).toBe(false)
  })
})

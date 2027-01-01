// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '$test-utils/disable_custom_elements'

import * as React from 'react'
import { render, screen } from '@testing-library/react'
import { MockContext } from '../../state/mock_context'
import DeleteConversationModal from './index'

describe('DeleteConversationModal', () => {
  it('marks Cancel as the initial focus target', () => {
    render(
      <MockContext aiChatOverrides={{ deletingConversationId: 'uuid-1' }}>
        <DeleteConversationModal />
      </MockContext>,
    )

    expect(screen.getByText('CHAT_UI_CANCEL_BUTTON_LABEL')).toHaveProperty(
      'autofocus',
      true,
    )
    expect(screen.getByText('CHAT_UI_DELETE_BUTTON_LABEL')).not.toHaveProperty(
      'autofocus',
      true,
    )
  })
})

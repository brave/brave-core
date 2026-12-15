// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { act, fireEvent, render, screen, waitFor } from '@testing-library/react'
import { AliasList } from '../content/email_aliases_list'
import {
  Alias,
  EmailAliasesServiceInterface,
  DEFAULT_MAX_ALIASES,
} from 'gen/brave/components/email_aliases/email_aliases.mojom-webui.js'
import { clickLeoButton } from './test_utils'
import { EmailAliasesLayoutContext } from '../content/email_aliases_layout'

const MAX_ALIASES = DEFAULT_MAX_ALIASES

// Mock the clipboard API
Object.assign(navigator, {
  clipboard: {
    writeText: jest.fn(),
  },
})

// Mock the email aliases service
const mockEmailAliasesService: EmailAliasesServiceInterface = {
  updateAlias: jest.fn(),
  deleteAlias: jest.fn(),
  generateAlias: jest.fn(),
  addObserver: jest.fn(),
}

describe('AliasList', () => {
  const mockAuthEmail = 'test@brave.com'

  const mockAliases: Alias[] = [
    {
      email: 'test1@brave.com',
      note: 'Test Alias 1',
      domains: ['brave.com'],
    },
    {
      email: 'test2@brave.com',
      note: 'Test Alias 2',
      domains: ['brave.com'],
    },
  ]

  const renderAliasList = () => {
    render(
      <AliasList
        aliases={mockAliases}
        authEmail={mockAuthEmail}
        aliasLimit={MAX_ALIASES}
        emailAliasesService={mockEmailAliasesService}
      />,
    )
  }

  const waitForTexts = async (expectedTexts: (string | RegExp)[]) => {
    await waitFor(() => {
      expectedTexts.forEach((text) => {
        expect(screen.getByText(text)).toBeInTheDocument()
      })
    })
  }

  const clickMenuItem = async (menuText: string) => {
    const menuItemText = screen.queryAllByText(menuText)[0]
    expect(menuItemText).toBeInTheDocument()

    const menuItem = menuItemText?.closest('leo-menu-item')
    expect(menuItem).toBeInTheDocument()

    if (menuItem) {
      await act(async () => {
        fireEvent.click(menuItem)
      })
    }
  }

  beforeEach(() => {
    jest.clearAllMocks()
    // Mock dialog.showModal
    HTMLDialogElement.prototype.showModal = jest.fn()
    HTMLDialogElement.prototype.close = jest.fn()
  })

  it('renders the alias list', async () => {
    renderAliasList()
    await waitForTexts([
      /test1@brave\.com/,
      /Test Alias 1/,
      /test2@brave\.com/,
      /Test Alias 2/,
    ])
  })

  it('disables create button when max aliases reached', () => {
    const maxAliases: Alias[] = Array.from({ length: MAX_ALIASES }, (_, i) => ({
      email: `alias${i}@brave.com`,
      note: `Note ${i}`,
      domains: ['brave.com'],
    }))
    render(
      <AliasList
        aliases={maxAliases}
        aliasLimit={MAX_ALIASES}
        authEmail={mockAuthEmail}
        emailAliasesService={mockEmailAliasesService}
      />,
    )

    // Check if create button is disabled
    const createButton = screen.getByText(
      S.SETTINGS_EMAIL_ALIASES_CREATE_ALIAS_LABEL,
    )
    expect(createButton).toHaveAttribute('isdisabled', 'true')
  })

  it('renders the create button below the list by default', () => {
    renderAliasList()

    const createButton = document.getElementById('create-new-item-button')!
    const list = screen.getByText('test2@brave.com')
    expect(
      list.compareDocumentPosition(createButton)
        & Node.DOCUMENT_POSITION_FOLLOWING,
    ).toBeTruthy()
  })

  it('renders the create button in the header when requested', () => {
    render(
      <EmailAliasesLayoutContext.Provider
        value={{ createButtonInHeader: true }}
      >
        <AliasList
          aliases={mockAliases}
          authEmail={mockAuthEmail}
          aliasLimit={MAX_ALIASES}
          emailAliasesService={mockEmailAliasesService}
        />
      </EmailAliasesLayoutContext.Provider>,
    )

    const createButton = document.getElementById('create-new-item-button')!
    const title = screen.getByText(S.SETTINGS_EMAIL_ALIASES_LIST_TITLE)
    expect(
      title.compareDocumentPosition(createButton)
        & Node.DOCUMENT_POSITION_FOLLOWING,
    ).toBeTruthy()
    expect(
      createButton.compareDocumentPosition(screen.getByText('test1@brave.com'))
        & Node.DOCUMENT_POSITION_FOLLOWING,
    ).toBeTruthy()
    expect(document.querySelectorAll('#create-new-item-button')).toHaveLength(1)
  })

  it('opens dialog when create button is clicked', async () => {
    renderAliasList()

    const createButton = screen.getByText(
      S.SETTINGS_EMAIL_ALIASES_CREATE_ALIAS_LABEL,
    )
    await act(async () => {
      clickLeoButton(createButton)
    })

    // Check title and description
    expect(
      screen.getByText(S.SETTINGS_EMAIL_ALIASES_CREATE_ALIAS_TITLE),
    ).toBeInTheDocument()
  })

  it('shows Edit Alias Modal when edit button is clicked', async () => {
    renderAliasList()

    await clickMenuItem(S.SETTINGS_EMAIL_ALIASES_EDIT)

    await waitForTexts([
      S.SETTINGS_EMAIL_ALIASES_EDIT_ALIAS_TITLE,
      S.SETTINGS_EMAIL_ALIASES_CANCEL_BUTTON,
      S.SETTINGS_EMAIL_ALIASES_SAVE_ALIAS_BUTTON,
    ])
    expect(
      screen.getByPlaceholderText(
        S.SETTINGS_EMAIL_ALIASES_EDIT_NOTE_PLACEHOLDER,
      ),
    ).toBeInTheDocument()
  })

  it('shows Delete Alias Modal when delete button is clicked', async () => {
    renderAliasList()

    await clickMenuItem(S.SETTINGS_EMAIL_ALIASES_DELETE)

    await waitForTexts([
      S.SETTINGS_EMAIL_ALIASES_DELETE_ALIAS_TITLE,
      S.SETTINGS_EMAIL_ALIASES_CANCEL_BUTTON,
      S.SETTINGS_EMAIL_ALIASES_DELETE_ALIAS_BUTTON,
    ])
  })
})

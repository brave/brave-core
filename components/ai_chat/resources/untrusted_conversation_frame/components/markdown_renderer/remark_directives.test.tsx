// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { render, screen, waitFor } from '@testing-library/react'
import * as Mojom from '../../../common/mojom'
import AssistantResponseContextProvider from '../assistant_response/assistant_response_context'
import MockContext from '../../mock_untrusted_conversation_context'
import MarkdownRenderer from '.'
import {
  remarkDirectives,
  ALLOWED_DIRECTIVES,
  directiveComponents,
} from './remark_directives'
import type { Node } from 'unist'
import * as React from 'react'

test('remarkDirectives processes allowed directives', () => {
  const tree: Node = {
    type: 'root',
    children: [
      {
        type: 'leafDirective',
        name: 'search',
        attributes: { query: 'test query', id: '123' },
        children: [],
      },
    ],
  }

  const plugin = remarkDirectives()
  plugin(tree)

  const directive = (tree as any).children[0]
  expect(directive.data).toBeDefined()
  expect(directive.data.hName).toBe('search')
  expect(directive.data.hProperties).toEqual({ query: 'test query', id: '123' })
})

test('remarkDirectives skips disallowed directives', () => {
  const tree: Node = {
    type: 'root',
    children: [
      {
        type: 'leafDirective',
        name: 'malicious',
        attributes: { foo: 'bar' },
        children: [],
      },
    ],
  }

  const plugin = remarkDirectives()
  plugin(tree)

  const directive = (tree as any).children[0]
  // Disallowed directives should not have data set
  expect(directive.data).toBeUndefined()
})

test('remarkDirectives handles multiple directives', () => {
  const tree: Node = {
    type: 'root',
    children: [
      {
        type: 'leafDirective',
        name: 'search',
        attributes: { query: 'first' },
        children: [],
      },
      {
        type: 'leafDirective',
        name: 'unauthorized',
        attributes: { bad: 'data' },
        children: [],
      },
      {
        type: 'leafDirective',
        name: 'search',
        attributes: { query: 'second' },
        children: [],
      },
    ],
  }

  const plugin = remarkDirectives()
  plugin(tree)

  // First directive should be processed
  expect((tree as any).children[0].data).toBeDefined()
  expect((tree as any).children[0].data.hName).toBe('search')
  expect((tree as any).children[0].data.hProperties).toEqual({ query: 'first' })

  // Second directive should be skipped
  expect((tree as any).children[1].data).toBeUndefined()

  // Third directive should be processed
  expect((tree as any).children[2].data).toBeDefined()
  expect((tree as any).children[2].data.hName).toBe('search')
  expect((tree as any).children[2].data.hProperties).toEqual({
    query: 'second',
  })
})

test('remarkDirectives preserves existing node data', () => {
  const tree: Node = {
    type: 'root',
    children: [
      {
        type: 'leafDirective',
        name: 'search',
        attributes: { query: 'test' },
        data: { existingProperty: 'preserved' },
        children: [],
      },
    ],
  }

  const plugin = remarkDirectives()
  plugin(tree)

  const directive = (tree as any).children[0]
  expect(directive.data.hName).toBe('search')
  expect(directive.data.hProperties).toEqual({ query: 'test' })
  expect(directive.data.existingProperty).toBe('preserved')
})

test('ALLOWED_DIRECTIVES contains expected directives', () => {
  expect(ALLOWED_DIRECTIVES).toContain('search')
  expect(ALLOWED_DIRECTIVES.length).toBeGreaterThan(0)
})

test('directiveComponents has components for all allowed directives', () => {
  ALLOWED_DIRECTIVES.forEach((directive) => {
    expect(directiveComponents[directive]).toBeDefined()
    expect(typeof directiveComponents[directive]).toBe('function')
  })
})

test('remarkDirectives converts textDirectives to plain text', () => {
  // remark-directive v4 parses time-like strings (e.g. "12:45") as textDirectives,
  // causing the ":45" part to be silently dropped. The fix converts all
  // textDirective nodes back to plain text nodes.
  const tree: Node = {
    type: 'root',
    children: [
      {
        type: 'textDirective',
        name: '45',
        children: [],
      },
    ],
  }

  const plugin = remarkDirectives()
  plugin(tree)

  const node = (tree as any).children[0]
  expect(node.type).toBe('text')
  expect(node.value).toBe(':45')
})

test('remarkDirectives converts multiple textDirectives to plain text', () => {
  const tree: Node = {
    type: 'root',
    children: [
      { type: 'textDirective', name: '45', children: [] },
      { type: 'textDirective', name: 'foo', children: [] },
    ],
  }

  const plugin = remarkDirectives()
  plugin(tree)

  expect((tree as any).children[0].type).toBe('text')
  expect((tree as any).children[0].value).toBe(':45')
  expect((tree as any).children[1].type).toBe('text')
  expect((tree as any).children[1].value).toBe(':foo')
})

test('search directive renders something', () => {
  const { container } = render(
    <AssistantResponseContextProvider events={[]}>
      <directiveComponents.search />
    </AssistantResponseContextProvider>,
  )
  expect(container).toBeTruthy()
})

test('remarkDirectives processes the tabSearch directive', () => {
  const tree: Node = {
    type: 'root',
    children: [
      {
        type: 'leafDirective',
        name: 'tabSearch',
        attributes: {},
        children: [],
      },
    ],
  }

  const plugin = remarkDirectives()
  plugin(tree)

  expect((tree as any).children[0].data.hName).toBe('tabSearch')
})

test('tabSearch directive searches for the query in its label', async () => {
  const searchForTabs = jest.fn(async () => ({ tabs: [] }))

  render(
    <MockContext uiHandler={{ searchForTabs }}>
      <directiveComponents.tabSearch>react hooks</directiveComponents.tabSearch>
    </MockContext>,
  )

  await waitFor(() => expect(searchForTabs).toHaveBeenCalledWith('react hooks'))
})

test('tabSearch directive renders nothing without a query', () => {
  const searchForTabs = jest.fn(async () => ({ tabs: [] }))

  const { container } = render(
    <MockContext uiHandler={{ searchForTabs }}>
      <directiveComponents.tabSearch />
    </MockContext>,
  )

  expect(container).toBeEmptyDOMElement()
  expect(searchForTabs).not.toHaveBeenCalled()
})

describe('workspace directive', () => {
  const workspaceContent: Mojom.AssociatedContent = {
    uuid: 'workspace-1',
    contentType: Mojom.ContentType.Workspace,
    contentId: 1,
    title: 'my-project',
    url: { url: 'workspace://0b5c3e2a-8f4d-4c1e-9a7b-2d6f8e1c3a5b' },
    contentUsedPercentage: 100,
    conversationTurnUuid: undefined,
    toolsAttached: true,
  }

  const renderMarkdown = (text: string) =>
    render(
      <MockContext overrides={{ associatedContent: [workspaceContent] }}>
        <MarkdownRenderer
          text={text}
          shouldShowTextCursor={false}
        />
      </MockContext>,
    )

  test('renders a button that opens the lightbox by default', () => {
    renderMarkdown('::workspace[src/app.tsx]')
    expect(
      screen.queryByTestId('workspace-file-viewer'),
    ).not.toBeInTheDocument()
    expect(screen.queryByTitle('app.tsx')).not.toBeInTheDocument()
    expect(screen.getByText('src/app.tsx')).toBeInTheDocument()
  })

  test('does not label the file button with a location', () => {
    const { container } = renderMarkdown('::workspace[src/app.tsx]')
    expect(screen.getByText('src/app.tsx')).toBeInTheDocument()
    expect(
      container.querySelector('[data-key="subtitle"]'),
    ).not.toBeInTheDocument()
  })

  test('embeds the file with {inline}', () => {
    renderMarkdown('::workspace[src/app.tsx]{inline}')
    expect(screen.getByTestId('workspace-file-viewer')).toBeInTheDocument()
    expect(screen.getByTitle('app.tsx')).toHaveAttribute(
      'src',
      expect.stringContaining('#file=src%2Fapp.tsx'),
    )
  })

  test('renders a button for PDFs even with {inline}', () => {
    renderMarkdown('::workspace[docs/Plan.PDF]{inline}')
    expect(
      screen.queryByTestId('workspace-file-viewer'),
    ).not.toBeInTheDocument()
    expect(screen.getByText('docs/Plan.PDF')).toBeInTheDocument()
  })

  test('ignores attributes other than inline', () => {
    renderMarkdown('::workspace[src/app.tsx]{foo=bar}')
    expect(
      screen.queryByTestId('workspace-file-viewer'),
    ).not.toBeInTheDocument()
  })
})

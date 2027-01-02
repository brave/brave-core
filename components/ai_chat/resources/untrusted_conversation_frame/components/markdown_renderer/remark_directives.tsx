// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.
import { CONTINUE, SKIP, visit } from 'unist-util-visit'
import type { Node } from 'unist'
import InlineTabSearch from '../assistant_response/inline_tab_search'
import WorkspaceFileButton from '../assistant_response/workspace_file_button'
import WorkspaceFileViewer from '../assistant_response/workspace_file_viewer'
import SearchWidget from '../search_widget/search_widget'
import * as React from 'react'
import { useAssistantEvents } from '../assistant_response/assistant_response_context'

export const ALLOWED_DIRECTIVES = ['search', 'tabSearch', 'workspace'] as const
type NodeType = Node & {
  name: string
  attributes: Record<string, string>
}

export function remarkDirectives() {
  return (tree: NodeType) => {
    // Note: Currently, we only support leaf directives, but there's no
    // technical limitation its just the only thing we need so far.
    visit(tree, ['leafDirective'], (node) => {
      const name = node.name

      // Only allow whitelisted directives.
      if (!(ALLOWED_DIRECTIVES as readonly string[]).includes(name)) {
        return SKIP
      }

      node.data = {
        hName: name,
        hProperties: node.attributes,
        ...node.data,
      }

      return CONTINUE
    })

    // Unfortunately as of version 4 remark-directive automatically parses all directives (even ones you haven't listed).
    // https://github.com/remarkjs/remark-directive/issues/19
    // This means text like 12:45 parses the :45 as a textDirective and hides it.
    // As a workaround, we just display all textDirectives as text.
    visit(tree, ['textDirective'], (node) => {
      node.type = 'text'
      ;(node as any).value = `:${node.name}`
      return CONTINUE
    })
  }
}

// Component types for supported directives.
export const directiveComponents: Record<
  (typeof ALLOWED_DIRECTIVES)[number],
  (props: any) => string | JSX.Element | null
> = {
  search: function (props: any) {
    const events = useAssistantEvents()
    const inlineSearchEvent = React.useMemo(
      () =>
        events.find(
          (event) => event.inlineSearchEvent?.query === props.children,
        )?.inlineSearchEvent,
      [events, props.children],
    )
    const results = React.useMemo(() => {
      if (!inlineSearchEvent) return []
      try {
        return JSON.parse(inlineSearchEvent.resultsJson)
      } catch {
        return []
      }
    }, [inlineSearchEvent])

    return (
      <SearchWidget
        query={props.children}
        type={props.type}
        results={results}
      />
    )
  },
  tabSearch: function (props: any) {
    const query =
      typeof props.children === 'string' ? props.children.trim() : ''
    if (!query) {
      return null
    }
    return <InlineTabSearch query={query} />
  },
  // `::workspace[path]` renders a button that opens the file in the lightbox;
  // `::workspace[path]{inline}` embeds the file in the conversation. PDFs
  // always get the button: the PDF viewer can't load inside this sandboxed
  // frame (sandboxed frames can't use plugins, and no sandbox token re-allows
  // them), so an embedded PDF would only show an error page.
  workspace: function (props: any) {
    const path = typeof props.children === 'string' ? props.children.trim() : ''
    if (!path) {
      return null
    }
    // A bare `{inline}` attribute is parsed as `inline=""`.
    if (props.inline !== undefined && !path.toLowerCase().endsWith('.pdf')) {
      return <WorkspaceFileViewer path={path} />
    }
    return <WorkspaceFileButton path={path} />
  },
}

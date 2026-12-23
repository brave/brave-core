// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Icon from '@brave/nala/react/icon'
import { formatLocale, getLocale } from '$web-common/locale'
import ConversationAreaButton from '../../../common/components/conversation_area_button'
import * as Mojom from '../../../common/mojom'
import { useUntrustedConversationContext } from '../../untrusted_conversation_context'
import { getToolPermissionImplications } from '../assistant_response/get_tool_permission_implications'
import CodeBlock from '../code_block'
import MarkdownRenderer from '../markdown_renderer'
import styles from './tool_permission_challenge.module.scss'

// Chromium's double click interval, which it also protects its prompts for.
const CLICK_PROTECTION_MS = 500

interface Props {
  /**
   * Can we approve or deny the permission challenge?
   */
  isInteractive: boolean

  /**
   * Requires non-null permissionChallenge
   */
  toolUseEvent: Mojom.ToolUseEvent

  /**
   * Display label for the tool that needs permission
   */
  toolLabel: string

  /**
   * The tool's arguments, already parsed from `toolUseEvent.argumentsJson` by
   * the parent. It is created by parsing LLM output, so it could be anything -
   * including `null` when the JSON was absent or malformed. In that case we
   * fall back to displaying the raw `argumentsJson`, since the user should
   * still be able to see what the tool was asked to do before allowing it.
   */
  toolInput?: any
}

/**
 * The exact arguments the tool would be called with, for the user to inspect
 * before granting permission. Renders nothing when there is nothing useful to
 * show, so that tools taking no arguments don't get an empty disclosure.
 */
function ToolArguments({
  toolInput,
  argumentsJson,
}: {
  toolInput: any
  argumentsJson: string
}) {
  const [isExpanded, setIsExpanded] = React.useState(false)

  const argumentsText = React.useMemo(() => {
    // Pretty-print whatever the parent managed to parse. Anything that came
    // out of JSON.parse is safe to re-stringify.
    if (typeof toolInput === 'object' && toolInput !== null) {
      // Don't show a disclosure for `{}` - there are no arguments to inspect.
      if (!Array.isArray(toolInput) && Object.keys(toolInput).length === 0) {
        return null
      }
      return JSON.stringify(toolInput, null, 2)
    }
    // Malformed, partial or non-object JSON - show it verbatim rather than
    // hiding the arguments the user is being asked to approve.
    return argumentsJson || null
  }, [toolInput, argumentsJson])

  if (!argumentsText) {
    return null
  }

  return (
    <div>
      <button
        className={styles.argumentsToggle}
        aria-expanded={isExpanded}
        data-testid='tool-arguments-toggle'
        onClick={() => setIsExpanded((expanded) => !expanded)}
      >
        {isExpanded
          ? getLocale(S.CHAT_UI_PERMISSION_CHALLENGE_HIDE_ARGUMENTS_BUTTON)
          : getLocale(S.CHAT_UI_PERMISSION_CHALLENGE_SHOW_ARGUMENTS_BUTTON)}
        <Icon name={isExpanded ? 'carat-down' : 'carat-right'} />
      </button>
      {isExpanded && (
        <div
          className={styles.arguments}
          data-testid='tool-arguments'
        >
          <CodeBlock.Block
            code={argumentsText}
            lang='json'
          />
        </div>
      )}
    </div>
  )
}

export default function ToolPermissionChallenge(props: Props) {
  const conversationContext = useUntrustedConversationContext()
  const toolPermissionImplications = getToolPermissionImplications(
    props.toolUseEvent.toolName,
  )

  const permissionChallenge = props.toolUseEvent.permissionChallenge

  // Another challenge can take this one's place, so ignore clicks until they
  // can't have been meant for the last one. The first one needs no wait.
  const { ignoreChallengeClicksUntil } = conversationContext
  const shownChallengeJson = React.useRef<string>(undefined)
  const challengeJson = JSON.stringify(permissionChallenge)
  React.useLayoutEffect(() => {
    if (shownChallengeJson.current || ignoreChallengeClicksUntil.current) {
      ignoreChallengeClicksUntil.current =
        performance.now() + CLICK_PROTECTION_MS
    }
    shownChallengeJson.current = challengeJson
  }, [ignoreChallengeClicksUntil, props.toolUseEvent.id, challengeJson])

  if (!permissionChallenge) {
    return null
  }

  const answer = (decision: Mojom.PermissionChallengeDecision) => {
    if (!props.isInteractive) {
      return
    }
    const now = performance.now()
    const shouldIgnore = now < ignoreChallengeClicksUntil.current
    // An ignored click counts too, so rapid clicks have to stop first.
    ignoreChallengeClicksUntil.current = now + CLICK_PROTECTION_MS
    if (shouldIgnore) {
      return
    }
    conversationContext.userActions?.processPermissionChallenge?.(
      props.toolUseEvent.id,
      permissionChallenge,
      decision,
    )
  }

  // Tools can provide a human-readable, markdown-formatted description of
  // what they want permission to do (e.g. website-provided WebMCP tools
  // describe themselves as "Brave AI would like to execute **name** on
  // **origin**" instead of the mangled model-facing tool name).
  const summary = permissionChallenge.description ? (
    <MarkdownRenderer
      text={permissionChallenge.description}
      shouldShowTextCursor={false}
    />
  ) : (
    <p>
      {formatLocale(S.CHAT_UI_PERMISSION_CHALLENGE_SUMMARY, {
        $1: <b>{props.toolLabel}</b>,
      })}
    </p>
  )

  return (
    <div
      data-testid='tool-permission-challenge'
      className={styles.container}
    >
      <div className={styles.header}>
        <Icon
          name='warning-triangle-filled'
          className={styles.headerIcon}
        />
        <span className={styles.headerText}>
          {permissionChallenge.title
            ?? getLocale(S.CHAT_UI_PERMISSION_CHALLENGE_HEADER)}
        </span>
      </div>

      <div className={styles.content}>
        {summary}

        {permissionChallenge.assessment && (
          <>
            <p>{getLocale(S.CHAT_UI_PERMISSION_CHALLENGE_ASSESSMENT_INTRO)}</p>
            <p className={styles.assessment}>
              {permissionChallenge.assessment}
            </p>
          </>
        )}

        {permissionChallenge.implications ? (
          <MarkdownRenderer
            text={permissionChallenge.implications}
            shouldShowTextCursor={false}
          />
        ) : (
          toolPermissionImplications && <p>{toolPermissionImplications}</p>
        )}
        {permissionChallenge.plan && (
          <p className={styles.assessment}>{permissionChallenge.plan}</p>
        )}

        <ToolArguments
          toolInput={props.toolInput}
          argumentsJson={props.toolUseEvent.argumentsJson}
        />

        <ConversationAreaButton
          className={styles.permissionButton}
          icon={<>✅</>}
          isDisabled={!props.isInteractive}
          onClick={() => answer(Mojom.PermissionChallengeDecision.kAllowOnce)}
        >
          <div
            className={styles.permissionButtonText}
            data-testid='permission-allow-once-button'
          >
            {getLocale(S.CHAT_UI_PERMISSION_CHALLENGE_ALLOW_BUTTON)}
          </div>
        </ConversationAreaButton>
        {/* Labelled as in the website tools dialog, since it sets the same
            thing. */}
        {permissionChallenge.supportsAllowSession && (
          <ConversationAreaButton
            className={styles.permissionButton}
            icon={<>🔁</>}
            isDisabled={!props.isInteractive}
            onClick={() =>
              answer(Mojom.PermissionChallengeDecision.kAllowSession)
            }
          >
            <div className={styles.permissionButtonText}>
              {getLocale(S.CHAT_UI_WEBSITE_TOOL_PERMISSION_ALLOW_SESSION)}
            </div>
          </ConversationAreaButton>
        )}
        <ConversationAreaButton
          className={styles.permissionButton}
          icon={<>❌</>}
          isDisabled={!props.isInteractive}
          onClick={() => answer(Mojom.PermissionChallengeDecision.kDeny)}
        >
          <div className={styles.permissionButtonText}>
            {getLocale(S.CHAT_UI_PERMISSION_CHALLENGE_DENY_BUTTON)}
          </div>
        </ConversationAreaButton>
      </div>
    </div>
  )
}

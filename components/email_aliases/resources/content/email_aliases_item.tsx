// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { Alias } from 'gen/brave/components/email_aliases/email_aliases.mojom-webui.js'
import { color, font, spacing } from '@brave/nala/tokens/css/variables'
import { formatLocale, getLocale } from '$web-common/locale'
import { onEnterKeyForDiv } from './on_enter_key'
import * as React from 'react'
import Button from '@brave/nala/react/button'
import ButtonMenu from '@brave/nala/react/buttonMenu'
import Col from './styles/Col'
import Icon from '@brave/nala/react/icon'
import Row from './styles/Row'
import styled from 'styled-components'
import Tooltip from '@brave/nala/react/tooltip'

const AliasItemRow = styled(Row)`
  font: ${font.default.regular};
  padding: ${spacing.l}
    var(--email-aliases-item-padding-inline, ${spacing['2Xl']});
  border-top: ${color.divider.subtle} 1px solid;
  justify-content: space-between;

  &:first-child {
    border-top: transparent;
  }
`

const AliasDetails = styled(Col)`
  flex: 1 1 auto;
  min-width: 0;
`

const AliasAnnotation = styled.div`
  font: ${font.small.regular};
  color: ${color.text.secondary};
  overflow-wrap: anywhere;
`

const EmailContainer = styled.div`
  cursor: pointer;
  font: ${font.default.regular};
  overflow-wrap: anywhere;
`

const AliasControls = styled(Row)`
  flex: 0 0 auto;
  margin-inline-start: ${spacing.m};
  user-select: none;
  column-gap: ${spacing.m};
  * {
    --leo-icon-color: ${color.icon.default};
  }
`

const AliasMenuItemContent = styled(Row)`
  gap: ${spacing.m};
  padding: 0;
`

const AliasMenuItem = ({
  onClick,
  iconName,
  text,
}: {
  onClick: EventListener
  iconName: string
  text: string
}) => (
  <leo-menu-item onClick={onClick}>
    <AliasMenuItemContent>
      <Icon name={iconName} />
      <span>{text}</span>
    </AliasMenuItemContent>
  </leo-menu-item>
)

const CopyToast = ({
  text,
  tabIndex,
  onCopy,
  children,
}: {
  text: string
  tabIndex?: number
  onCopy?: () => void
  children: React.ReactNode
}) => {
  const [copied, setCopied] = React.useState<boolean>(false)
  const copy = () => {
    navigator.clipboard.writeText(text)
    onCopy?.()
    setCopied(true)
    setTimeout(() => setCopied(false), 1000)
  }
  return (
    <div
      tabIndex={tabIndex}
      data-testid='copy-toast'
      onKeyDown={onEnterKeyForDiv(copy)}
      onClick={copy}
    >
      {copied ? (
        <Tooltip
          text={getLocale(S.SETTINGS_EMAIL_ALIASES_COPIED_TO_CLIPBOARD)}
          mode='mini'
        >
          {children}
        </Tooltip>
      ) : (
        children
      )}
    </div>
  )
}

export const AliasItem = ({
  alias,
  onCopy,
  onEdit,
  onDelete,
}: {
  alias: Alias
  onCopy: () => void
  onEdit: () => void
  onDelete: () => void
}) => (
  <AliasItemRow>
    <AliasDetails>
      <CopyToast
        text={alias.email}
        onCopy={onCopy}
      >
        <EmailContainer
          title={getLocale(S.SETTINGS_EMAIL_ALIASES_CLICK_TO_COPY_ALIAS)}
        >
          {alias.email}
        </EmailContainer>
      </CopyToast>
      {(alias.note || alias.domains) && (
        <AliasAnnotation>
          {alias.note}
          {alias.domains && alias.note && <span>. </span>}
          {alias.domains
            && formatLocale(S.SETTINGS_EMAIL_ALIASES_USED_BY, {
              $1: alias.domains?.join(', '),
            })}
        </AliasAnnotation>
      )}
    </AliasDetails>
    <AliasControls>
      <CopyToast
        text={alias.email}
        tabIndex={0}
        onCopy={onCopy}
      >
        <Button
          fab
          title={getLocale(S.SETTINGS_EMAIL_ALIASES_CLICK_TO_COPY_ALIAS)}
          kind='plain-faint'
          size='medium'
        >
          <Icon name='copy' />
        </Button>
      </CopyToast>
      <ButtonMenu anchor-content='more-vertical'>
        <Button
          fab
          slot='anchor-content'
          name='more'
          kind='plain-faint'
          size='large'
        >
          <Icon name='more-vertical' />
        </Button>
        <AliasMenuItem
          iconName='edit-pencil'
          text={getLocale(S.SETTINGS_EMAIL_ALIASES_EDIT)}
          onClick={onEdit}
        />
        <AliasMenuItem
          iconName='trash'
          text={getLocale(S.SETTINGS_EMAIL_ALIASES_DELETE)}
          onClick={onDelete}
        />
      </ButtonMenu>
    </AliasControls>
  </AliasItemRow>
)

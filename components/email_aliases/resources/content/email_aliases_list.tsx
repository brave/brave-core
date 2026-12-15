// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { AliasItem } from './email_aliases_item'
import { color, spacing, radius } from '@brave/nala/tokens/css/variables'
import {
  DeleteAliasModal,
  EditMode,
  EmailAliasModal,
} from './email_aliases_modal'
import { EmailAliasesLayoutContext } from './email_aliases_layout'
import { getLocale, formatLocale } from '$web-common/locale'
import * as React from 'react'
import Button from '@brave/nala/react/button'
import Col from './styles/Col'
import Description from './styles/Description'
import Dialog from '@brave/nala/react/dialog'
import Row from './styles/Row'
import styled from 'styled-components'
import {
  Alias,
  EmailAliasesMetricsRemote,
  EmailAliasesServiceInterface,
} from 'gen/brave/components/email_aliases/email_aliases.mojom-webui.js'

const Container = styled.div`
  padding-bottom: ${spacing.s};
`

const AliasListIntro = styled(Row)`
  justify-content: space-between;
  padding: ${spacing.l} ${spacing['2Xl']};
`

// The --email-aliases-* variables let a host page (e.g. the Android settings
// page) override the list layout; the fallbacks are the desktop values.
const Aliases = styled.div`
  border: ${color.divider.subtle} 1px solid;
  border-radius: var(--email-aliases-list-radius, ${radius.m});
  margin: ${spacing.l} var(--email-aliases-list-margin-inline, ${spacing.xl})
    ${spacing.xl};
`

const CreateButton = styled(Button)`
  padding-left: var(--email-aliases-list-margin-inline, ${spacing.xl});
  padding-bottom: ${spacing.xl};
  width: fit-content;
`

const HeaderCreateButton = styled(Button)`
  flex: none;
  margin-inline-start: ${spacing.l};
`

const IntroText = styled(Col)`
  flex: 1 1 auto;
  min-width: 0;
`

const AliasDialog = styled(Dialog)`
  --leo-dialog-backdrop-background: ${color.dialogs.scrimBackground};
  --leo-dialog-padding: ${spacing['2Xl']};
`

export type EditState = {
  mode: EditMode
  alias?: Alias
}

export const ListIntroduction = ({
  aliasLimit,
  action,
}: {
  aliasLimit: number
  action?: React.ReactNode
}) => (
  <AliasListIntro>
    <IntroText>
      <h4>{getLocale(S.SETTINGS_EMAIL_ALIASES_LIST_TITLE)}</h4>
      <Description>
        {formatLocale(S.SETTINGS_EMAIL_ALIASES_CREATE_DESCRIPTION, {
          $1: aliasLimit,
        })}
      </Description>
    </IntroText>
    {action}
  </AliasListIntro>
)

export const AliasList = ({
  aliases,
  authEmail,
  emailAliasesService,
  metrics,
  aliasLimit,
}: {
  emailAliasesService: EmailAliasesServiceInterface
  aliases: Alias[]
  authEmail: string
  metrics?: EmailAliasesMetricsRemote
  aliasLimit: number
}) => {
  const [editState, setEditState] = React.useState<EditState>({ mode: 'None' })
  const { createButtonInHeader } = React.useContext(EmailAliasesLayoutContext)
  const createButtonProps = {
    id: 'create-new-item-button',
    isDisabled: aliases.length >= aliasLimit,
    kind: 'filled' as const,
    name: 'create-alias',
    title: getLocale(S.SETTINGS_EMAIL_ALIASES_CREATE_ALIAS_TITLE),
    onClick: () => setEditState({ mode: 'Create' }),
  }
  const createButtonLabel = getLocale(
    S.SETTINGS_EMAIL_ALIASES_CREATE_ALIAS_LABEL,
  )
  return (
    <Container>
      <ListIntroduction
        aliasLimit={aliasLimit}
        action={
          createButtonInHeader && (
            <HeaderCreateButton
              {...createButtonProps}
              size='medium'
            >
              {createButtonLabel}
            </HeaderCreateButton>
          )
        }
      />
      <Aliases>
        {aliases.map((alias) => (
          <AliasItem
            key={alias.email}
            alias={alias}
            onCopy={() => metrics?.onAliasCopied()}
            onEdit={() => setEditState({ mode: 'Edit', alias: alias })}
            onDelete={() => setEditState({ mode: 'Delete', alias: alias })}
          ></AliasItem>
        ))}
      </Aliases>
      {!createButtonInHeader && (
        <CreateButton {...createButtonProps}>{createButtonLabel}</CreateButton>
      )}
      <AliasDialog
        isOpen={editState.mode !== 'None'}
        onClose={() => setEditState({ mode: 'None' })}
        backdropClickCloses
        modal
        showClose
      >
        {editState.mode === 'Delete' && editState.alias && (
          <DeleteAliasModal
            onReturnToMain={() => setEditState({ mode: 'None' })}
            alias={editState.alias}
            emailAliasesService={emailAliasesService}
          />
        )}
        {(editState.mode === 'Create' || editState.mode === 'Edit') && (
          <EmailAliasModal
            onReturnToMain={() => setEditState({ mode: 'None' })}
            editing={editState.mode === 'Edit'}
            editAlias={editState.alias}
            mainEmail={authEmail}
            aliases={aliases}
            aliasLimit={aliasLimit}
            emailAliasesService={emailAliasesService}
          />
        )}
      </AliasDialog>
    </Container>
  )
}

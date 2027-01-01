// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import Button from '@brave/nala/react/button'
import Icon from '@brave/nala/react/icon'

// Constants
import { MAX_ZCASH_MEMO_LENGTH } from '../../constants/magics'

// Utils
import { getLocale } from '../../../../../../common/locale'
import { getUtf8ByteLength } from '../../../../../utils/string-utils'

// Styled Components
import { Column, Text } from '../../../../../components/shared/style'
import { MemoInput } from './add_memo.style'

interface Props {
  memoText: string
  onUpdateMemoText: (value: string) => void
}

export const AddMemo = (props: Props) => {
  const { memoText, onUpdateMemoText } = props

  // State
  const [showMemoTextInput, setShowMemoTextInput] =
    React.useState<boolean>(false)

  // Memos
  const memoByteLength = React.useMemo(() => {
    return getUtf8ByteLength(memoText)
  }, [memoText])

  // Methods
  const onAddOrRemoveTextMemo = React.useCallback(() => {
    if (showMemoTextInput) {
      onUpdateMemoText('')
      setShowMemoTextInput(false)
      return
    }
    setShowMemoTextInput(true)
  }, [showMemoTextInput, onUpdateMemoText])

  return (
    <Column
      fullWidth={true}
      alignItems='flex-start'
      gap='8px'
      padding='16px 0px 0px 0px'
    >
      {showMemoTextInput && (
        <MemoInput
          value={memoText}
          onInput={(e) => onUpdateMemoText(e.value)}
          placeholder={getLocale(S.BRAVE_WALLET_ENTER_A_MESSAGE)}
          showErrors={memoByteLength > MAX_ZCASH_MEMO_LENGTH}
        >
          <Text
            textSize='12px'
            isBold={true}
            textColor='primary'
          >
            {getLocale(S.BRAVE_WALLET_MESSAGE_OPTIONAL)}
          </Text>
          <span slot='extra'>
            {memoByteLength}/{MAX_ZCASH_MEMO_LENGTH}
          </span>
          <Text
            textSize='12px'
            isBold={true}
            textColor='error'
            slot='errors'
            textAlign='left'
          >
            {getLocale(S.BRAVE_WALLET_MEMO_LENGTH_ERROR)}
          </Text>
        </MemoInput>
      )}
      <Button
        kind='plain'
        size='medium'
        onClick={onAddOrRemoveTextMemo}
      >
        <Icon
          name={showMemoTextInput ? 'trash' : 'plus-add'}
          slot='icon-before'
        />
        {showMemoTextInput
          ? getLocale(S.BRAVE_WALLET_REMOVE_MEMO)
          : getLocale(S.BRAVE_WALLET_ADD_MEMO)}
      </Button>
    </Column>
  )
}

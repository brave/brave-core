// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { type ConversationDataJson } from '../../../common/conversation_serialization'

// A thread branching from the snake plant watering answer in ./threads.
const conversation: ConversationDataJson = {
  'messages': [
    {
      'uuid': 'thread-user-1',
      'text': 'Does that change if it is in a terracotta pot?',
      'characterType': 0,
      'actionType': 5,
      'edits': [],
      'createdTime': {
        'internalValue': {
          '$bigint': '13278618001800000',
        },
      },
      'events': [],
      'uploadedFiles': [],
      'fromBraveSearchSERP': false,
      'modelKey': '1',
      'childThreadUuids': [],
    },
    {
      'uuid': 'thread-assistant-1',
      'text': '',
      'characterType': 1,
      'actionType': 0,
      'edits': [],
      'createdTime': {
        'internalValue': {
          '$bigint': '13278618001900000',
        },
      },
      'events': [
        {
          'completionEvent': {
            'completion':
              'Yes. Terracotta is porous and wicks moisture out of the soil, so it dries faster. Check the soil every 1–2 weeks and water once it is completely dry.',
          },
        },
      ],
      'uploadedFiles': [],
      'fromBraveSearchSERP': false,
      'modelKey': '1',
      'childThreadUuids': [],
    },
  ],
  'associatedContent': [],
  'title': '',
}

export default conversation

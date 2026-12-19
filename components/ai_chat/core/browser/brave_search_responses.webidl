/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

// Schema for Brave Search responses.
dictionary Answer {
  required DOMString text;
};

dictionary QuerySummary {
  required sequence<Answer> answer;
  required DOMString query;
};

dictionary QuerySummaryResponse {
  required sequence<QuerySummary> conversation;
};

interface BraveSearchResponses {};

partial interface Browser {
  static attribute BraveSearchResponses braveSearchResponses;
};

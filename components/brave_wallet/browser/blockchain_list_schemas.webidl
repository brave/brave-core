/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

// Schema types used by brave wallet to parse data served by component updater
dictionary RestrictedAddressesList {
  required sequence<DOMString> addresses;
};

interface BlockchainLists {};

partial interface Browser {
  static attribute BlockchainLists blockchainLists;
};

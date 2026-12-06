# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Register action ids for Brave-only commands that have accelerators.
#
# Without an action id, AcceleratorTableTest.EveryAcceleratorMapsToAnAction
# fails for any Brave accelerator whose command has no entry here.
cxx.macro_list("CHROME_COMMON_ACTION_IDS", prepend = ["E(kActionToggleTabMute, IDC_TOGGLE_TAB_MUTE)", "E(kActionToggleSidebar, IDC_TOGGLE_SIDEBAR)", "E(kActionNewOffTheRecordWindowTor, IDC_NEW_OFFTHERECORD_WINDOW_TOR)", "E(kActionCommander, IDC_COMMANDER)"])

# Register Brave's side panel action ids.
cxx.macro_list("SIDE_PANEL_ACTION_IDS", prepend = ["E(kActionSidePanelShowPlaylist)", "E(kActionSidePanelShowChatUI)", "E(kActionSidePanelShowBraveNews)", "E(kActionSidePanelShowWallet)"])

# Register Brave's toolbar action ids.
cxx.macro_list("TOOLBAR_PINNABLE_ACTION_IDS", prepend = ["E(kActionShowPartitionedStorage)", "E(kActionShowPsstIcon)", "E(kActionShowSpeedreader)", "E(kActionShowWaybackMachine)", "E(kActionShowPlaylistPageAction)", "E(kActionShowOnionLocation)", "E(kActionShowBraveNews)"])

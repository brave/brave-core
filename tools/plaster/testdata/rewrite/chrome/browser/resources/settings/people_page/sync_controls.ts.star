# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

ts.type(
    "SettingsSyncControlsElement",
    ts.properties(
        # Declare the AI Chat sync toggle's reactive properties.
        re.match(re.pattern(r"(static override get properties\(\) \{\n *return \{.*?\n)( *)(\};\n *\})", dotall = True), replace = "${1}\n      isAiChatSyncEnabled_: {type: Boolean},\n      aiChatCheckboxLabel_: {type: String},\n${2}${3}"),
    ),
    # Initialize the AI Chat sync toggle's state and label.
    #
    # Read at runtime because the AI Chat strings aren't registered in builds
    # without AI Chat, so $i18n{} can't be used in the template.
    ts.method(
        "connectedCallback",
        # Notify sync of the page visit from Brave's sync setup route.
        #
        # Brave hosts these controls under BRAVE_SYNC_SETUP, not SYNC_ADVANCED.
        re.match(re.pattern(r"currentRoute === routes\.SYNC_ADVANCED"), replace = "currentRoute === routes.BRAVE_SYNC_SETUP"),
        insert_before = """protected accessor isAiChatSyncEnabled_: boolean =
    loadTimeData.valueExists('isBraveSyncAIChatEnabled') &&
    loadTimeData.getBoolean('isBraveSyncAIChatEnabled');
protected accessor aiChatCheckboxLabel_: string =
    this.isAiChatSyncEnabled_ ?
    loadTimeData.getString('aiChatCheckboxLabel') :
    '';

""",
    ),
    # Let toggles follow "Sync everything" when there is no sync status.
    #
    # Brave's sync page doesn't hand these controls a sync status, so the
    # upstream logic would leave every toggle disabled.
    ts.method(
        "disableTypeCheckBox_",
        # Drop the now-redundant `!!` on syncAllDataTypes.
        #
        # The guard above narrows syncPrefs to defined, so lint rejects the `!!`.
        re.match(re.pattern(r"(SignedInState\.SYNCING\) \{\n *return )!!this\.syncPrefs\?\.syncAllDataTypes;"), replace = "${1}this.syncPrefs?.syncAllDataTypes;"),
        prepend = """if (dataTypeManaged) {
  return true;
}
if (!this.syncStatus || !this.syncPrefs) {
  return !!this.syncPrefs?.syncAllDataTypes;
}""",
    ),
)

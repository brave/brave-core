# The interface has no such member.
ts.interface("Prefs", add_members = ["aiChatSynced: boolean;"], after = "bookmarksSynced")

# Already imported from the module.
ts.imports(add_named = {"//resources/lit/v3_0/lit.rollup.js": "html"})

# In both objects.
ts.object_key("key", set = "3")

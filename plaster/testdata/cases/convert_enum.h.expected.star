# Brave's forward declaration.
cxx.includes(after = "class BraveCommand;")

# Brave's commands.
# More of Brave's commands.
cxx.enum("Command", add_entries = ["kBraveShare = 2", "kBraveCopy = 3", "kBravePaste = 4"], last = "kMaxValue")

# Brave's tree node.
cxx.enum("Type", add_entries = "TREE_NODE")

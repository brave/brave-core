# Brave rewrites the URL of the overload taking flags.
cxx.function("Navigator::Navigate", signature = "const GURL&, int", prepend = "brave::RewriteURL(url);")

# The anonymous enum, by one of its entries.
cxx.enum(containing = "kSkipDraw", add_entries = ["kSkipBraveShields = 1 << 2"])

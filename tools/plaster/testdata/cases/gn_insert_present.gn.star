# Already there: gn edit would do nothing, which is an error.
gn.target("browser", insert = {"public_deps": "//base"})

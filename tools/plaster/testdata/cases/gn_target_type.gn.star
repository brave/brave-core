# `type` names the declaring call, which tells the two apart.
gn.target("browser", type = "static_library", add = {"deps": "brave_deps"})

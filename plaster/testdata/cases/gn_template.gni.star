# `target_name` is declared in both templates; the template tells them apart.
gn.template("generate_bindings",
    gn.target("target_name", add = {"inputs": "brave_inputs"}),
)

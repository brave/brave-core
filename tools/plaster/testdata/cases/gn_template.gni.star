# `target_name` is declared in both templates; the template tells them apart.
gn.template(
    "generate_bindings",
    # Exercises gn.target("target_name").
    gn.target("target_name", add = {"inputs": "brave_inputs"}),
)

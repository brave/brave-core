# Added after `name`, or set where upstream has it, marked either way.
json5.entry("Added", set_runtime_feature_state = json5.DISABLED)

# Exercises json5.entry("Existing").
json5.entry("Existing", set_runtime_feature_state = json5.DISABLED)

# Exercises json5.entry("Backed").
json5.entry("Backed", set = {"base_feature": '"BackedRuntime"'})

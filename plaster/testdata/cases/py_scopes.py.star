# After the last import.
py.imports(add = "import brave_utils")

# Ahead of the comment heading the tuple.
py.assignment("IGNORED", prepend_element = "r'.Brave'")

# A one-line list.
py.assignment("DISABLED", append_element = "'d'", remove_element = "'b'")

# A wrapper, set apart by two blank lines.
py.function(
    "build",
    # Elements, comments aside.
    py.assignment("cmd", where_element = "'tool'", remove_element = ["'--map-id-template'", "f'{options.name}'"]),
    # One more argument.
    py.call("run", add_argument = "env=env"),
    # `and` binds tighter than `or`.
    py.condition("options.verbose and options.debug", add_or = "options.brave"),
    # After the docstring.
    prepend = "env = brave_utils.env()",
    insert_after = "def brave_build(options):\n  return build(options)",
    add_decorator = "brave_utils.traced",
)

py.type(
    "Config",
    # Ahead of the method.
    py.assignment("channel", insert_after = "branding: str = ''"),
    # At the start of the method.
    py.method("suffix", prepend = "if self.branding == 'brave':\n  return ''"),
)

# Before main runs.
py.main_guard(prepend = "brave_utils.setup()")

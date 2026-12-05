# The first imports.
# Goes above the first ones.
ts.imports(add = ["import './brave_overrides.js';", "import './brave_a.js';", "import './brave_b.js';"])

# Free the tag for Brave's subclass.
ts.call("customElements.define", where_arg = "Foo", remove = True)

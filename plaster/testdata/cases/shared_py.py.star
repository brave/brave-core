# Brave flushes its logs before each exit code.
py.function("main", before_return = "brave_logging.flush()")

# Brave's build runs no legacy entry point.
py.function("legacy_main", remove = True)

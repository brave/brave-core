# After the namespace opens.
re.match(re.pattern(r"^([ \t]*namespace foo \{[ \t]*)(?:\n|\z)", multiline = True), replace = "${1}\n#include \"brave/foo.h\"\n")

# Before the registration, indented as the code says.
re.match(re.pattern(r"^([ \t]*Register\(\);[ \t]*)$", multiline = True), replace = "  BraveRegister();\n${1}")

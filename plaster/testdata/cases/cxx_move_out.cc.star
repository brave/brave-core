cxx.namespace(
    cxx.ANONYMOUS,
    # Move `CanonicalizeHostForMatching()` out of the anonymous namespace.
    #
    # It becomes the `URLPattern` static member Brave's Debounce and
    # Request-OTR rules call.
    cxx.function(
        "CanonicalizeHostForMatching",
        # Define it as the static member, which moves with it.
        re.match(
            re.literal("std::string_view CanonicalizeHostForMatching(std::string_view host_piece) {"),
            replace = "// static\nstd::string_view URLPattern::CanonicalizeHostForMatching(\n    std::string_view host_piece) {",
        ),
        move = cxx.AFTER_NAMESPACE,
    ),
)

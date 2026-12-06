cxx.function(
    "Create",
    # Brave's mode comes first in the first switch.
    cxx.switch("mode", add_case = snippet("""
        case Mode::kBrave:
          return nullptr;
    """), nth = 1),
    # And after the last of the second's cases but `default`.
    cxx.switch("mode", add_case = snippet("""
        case Mode::kBrave:
          break;
    """), nth = 2),
    # Brave's factory, in place of `std::make_unique<Delegate>`.
    cxx.construction("Delegate", factory = "CreateBraveDelegate", expect = 1),
)

# Brave's count, around upstream's.
cxx.function(
    "Widget::Count",
    rename_to_impl = "Count_ChromiumImpl",
    wrapper = "return BraveCount(type, Count_ChromiumImpl(type));",
)
cxx.function(
    "Widget::Draw",
    # Drawn through Brave's filter.
    cxx.call("canvas->DrawImage", wrap = "BraveFilter([&] { {}; })"),
    cxx.switch(
        "mode_",
        # Brave has no legacy mode.
        cxx.case("Mode::kLegacy", remove = True),
    ),
)

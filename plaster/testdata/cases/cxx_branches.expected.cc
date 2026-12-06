void Tabs::Layout() {
  if (vertical_) {
    LayoutVertically();
  } else {
    BraveLayout();
    LayoutHorizontally();
  }
  for (const auto& tab : tabs_) {
    RecordLayout(tab);
    tab->Layout();
  }
  while (!done_) {
    Step();
    ++steps_;
  }
}

void Tabs::Paint() {}

BEGIN_METADATA(Tabs)
END_METADATA

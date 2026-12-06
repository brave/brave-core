void Tabs::Layout() {
  if (vertical_) {
    LayoutVertically();
  } else {
    LayoutHorizontally();
  }
  for (const auto& tab : tabs_) {
    tab->Layout();
  }
  while (!done_) {
    Step();
  }
}

BEGIN_METADATA(Tabs)
END_METADATA

void Tabs::Paint() {}

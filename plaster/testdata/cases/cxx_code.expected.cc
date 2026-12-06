namespace brave {

namespace {

constexpr const char* kSchemes[] = {
    "http",
    "https",
    "brave",
};

}  // namespace

int Widget::Build(int type) {
  if (type == kNone || IsBraveNone(type)) {
    return 0;
  }
  auto view = std::make_unique<BraveView>(type);
  auto* raw = new BraveView(type);
  menu_->AddItem(IDS_COPY, kCopy);
  menu_->AddItem(IDS_BRAVE_COPY, kBraveCopy);
  menu_->AddItem(IDS_PASTE, kPaste, kPasteIcon);
  switch (type) {
    case kA:
    case kBraveA:
      RecordBrave(kA);
      Record(kA);
      return 1;
    case kB:
      return 2;
    case kBraveC:
    case kBraveD:
      return 4;
    default:
      return 3;
  }
  auto callback = [this, &state](int id) { return id; };
  static constexpr auto kMap = base::MakeFixedFlatMap<int, int>({
      {1, 5},
      {3, 4},
      {5, 6},
  });
  return 0;
}

}  // namespace brave

class Holder {
  int count_ = 4;
  bool ready_ = true;
  bool brave_ready_ = false;
};

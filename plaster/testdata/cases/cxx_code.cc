namespace brave {

namespace {

constexpr const char* kSchemes[] = {
    "http",
    "https",
};

}  // namespace

int Widget::Build(int type) {
  if (type == kNone) {
    return 0;
  }
  auto view = std::make_unique<View>(type);
  auto* raw = new View(type);
  menu_->AddItem(IDS_COPY, kCopy);
  menu_->AddItem(IDS_PASTE, kPaste);
  switch (type) {
    case kA:
      Record(kA);
      return 1;
    case kB:
      return 2;
    default:
      return 3;
  }
  auto callback = [this](int id) { return id; };
  static constexpr auto kMap = base::MakeFixedFlatMap<int, int>({
      {1, 2},
      {3, 4},
  });
  LOG(INFO) << "built";
  return 0;
}

}  // namespace brave

class Holder {
  int count_ = 3;
  bool ready_;
};

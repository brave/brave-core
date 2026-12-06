std::unique_ptr<Delegate> Create(Mode mode, Kind kind) {
  switch (mode) {
    case Mode::kBrave:
      return nullptr;
    case Mode::kA:
      return CreateBraveDelegate(1);
    case Mode::kB:
      break;
  }
  switch (mode) {
    case Mode::kBrave:
      break;
    case Mode::kA:
      return nullptr;
    default:
      break;
  }
  return nullptr;
}

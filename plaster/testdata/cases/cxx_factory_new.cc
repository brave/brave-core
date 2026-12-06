std::unique_ptr<Delegate> Create(Mode mode, Kind kind) {
  switch (mode) {
    case Mode::kA:
      return std::make_unique<Delegate>(1);
    case Mode::kB:
      break;
  }
  switch (mode) {
    case Mode::kA:
      return nullptr;
    default:
      break;
  }
  return base::WrapUnique(new Delegate(2));
}

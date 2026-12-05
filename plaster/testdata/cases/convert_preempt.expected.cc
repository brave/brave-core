void Foo::Run(int value) {
  BraveSecond();
  // Indented by the author to compensate for a fixed indent.
  BraveFirst(value);
  Step(value);
}

bool Foo::IsEnabled() const {
  if (IsBraveForced()) return true;
  return enabled_;
}

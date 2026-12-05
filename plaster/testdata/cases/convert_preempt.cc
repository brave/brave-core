void Foo::Run(int value) {
  Step(value);
}

bool Foo::IsEnabled() const {
  return enabled_;
}

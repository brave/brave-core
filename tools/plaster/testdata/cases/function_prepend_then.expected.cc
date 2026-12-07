void Foo::Inside() {
  [&]() -> void {
  if (skip_) return;
  Compute();
  }();
  Log();
}

void Foo::Outside() {
  if (skip_) return;
  [&]() -> void {
  Compute();
  }();
  Log();
}

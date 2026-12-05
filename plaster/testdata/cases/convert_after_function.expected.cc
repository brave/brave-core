void Foo::Inside() {
  [&]() -> void {
  if (skip_) return;
  Compute();
  }();
  Log();
}

bool Foo::Outside() {
  if (skip_) return false;
  bool result = [&]() -> bool {
  return Compute();
  }();
  Log(result);
  return result;
}

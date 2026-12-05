namespace foo {

bool IsEnabled() {
  if (IsBraveForced()) return true;
#if BUILDFLAG(IS_ANDROID)
  return false;
#endif
  return true;
}

void Run(int value) {
  if (value < 0) return;
  Step(value);
}

class Fixture {
  void SetUp() {
    BraveSetUp();
    if (skip_) {
      return;
    }
    Prepare();
  }
};

}  // namespace foo

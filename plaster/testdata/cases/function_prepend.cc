namespace foo {

bool IsEnabled() {
#if BUILDFLAG(IS_ANDROID)
  return false;
#endif
  return true;
}

void Run(int value) {
  Step(value);
}

class Fixture {
  void SetUp() {
    Prepare();
  }
};

}  // namespace foo

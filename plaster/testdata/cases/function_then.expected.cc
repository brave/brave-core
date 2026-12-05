void Register() {
  [&]() -> void {
  RegisterUpstream();
  }();
  RegisterBrave();
}

const Result& Foo::Get() const {
  const Result& result = [&]() -> const Result& {
  return result_;
  }();
  Check(result);
  return result;
}

auto Foo::Make() -> std::unique_ptr<Foo> {
  std::unique_ptr<Foo> made = [&]() -> std::unique_ptr<Foo> {
  return std::make_unique<Foo>();
  }();
  Track(made.get());
  return made;
}

int Foo::Count() {
  long count = [&]() -> long {
  return 1;
  }();
  Log(count);
  return count;
}

class Fixture {
  void SetUp() {
    [&]() -> void {
    Prepare();
    }();
    BraveSetUp();
  }
};

void Register() {
  RegisterUpstream();
}

const Result& Foo::Get() const {
  return result_;
}

auto Foo::Make() -> std::unique_ptr<Foo> {
  return std::make_unique<Foo>();
}

int Foo::Count() {
  return 1;
}

class Fixture {
  void SetUp() {
    Prepare();
  }
};

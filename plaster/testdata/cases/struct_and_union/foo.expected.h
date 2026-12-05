struct Foo {
  virtual void Bar();

 private:
  friend class Brave;
  int baz_;
};

union Qux_ChromiumImpl {
  int i;
  float f;
};

class Foo {
 public:
  void Bar();

 protected:
  virtual void Hook() = 0;

 private:
  friend class Qux;
  int baz_;
};
